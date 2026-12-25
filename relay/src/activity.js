import {HEX,response,hash,same,boundedJson} from './shared.js';
// Opt-in presence directory. No service accounts/audio; profiles and tickets expire automatically.
const ONLINE=30000, PRESENCE_TTL=120000, TICKET_TTL=60000;
const cleanText=(v,n)=>typeof v==='string'?v.replace(/[\x00-\x1f\x7f\u202a-\u202e\u2066-\u2069]/g,'').trim().slice(0,n):'';
export class ActivityDirectory {
 constructor(ctx,env){this.ctx=ctx;this.env=env;this.people=new Map();this.tickets=new Map();ctx.blockConcurrencyWhile(async()=>{for(const [k,v] of await ctx.storage.list({prefix:'p:',limit:1000}))this.people.set(k.slice(2),v);for(const[k,v]of await ctx.storage.list({prefix:'t:',limit:2000}))this.tickets.set(k.slice(2),v);});}
 online(p){return !!p && Date.now()-p.at<ONLINE;}
 visible(p,viewer){return this.online(p) && (p.visibility===2 || (p.visibility===1 && p.friends.includes(viewer) && this.people.get(viewer)?.friends.includes(p.id)));}
 allowed(p,viewer){return this.visible(p,viewer)&&p.allowJoin&&!!p.room;}
 async prune(){let keys=[];for(const[id,p]of this.people)if(Date.now()-p.at>PRESENCE_TTL){this.people.delete(id);keys.push('p:'+id);}for(const[id,t]of this.tickets)if(t.exp<Date.now()){this.tickets.delete(id);keys.push('t:'+id);}if(keys.length)await this.ctx.storage.delete(keys);}
 async fetch(request){
  const u=new URL(request.url),viewer=request.headers.get('x-plavno-profile')||'',key=request.headers.get('x-plavno-key')||'';
  if(!HEX.test(viewer)||!HEX.test(key)||!same((await hash(key)).slice(0,32),viewer))return response({error:'unauthorized'},401);
  if(request.method==='PUT' && u.pathname==='/v1/activity/me'){
   let b;try{b=await boundedJson(request);}catch{return response({error:'invalid_profile'},400);}
   if(!b || ![0,1,2].includes(b.visibility)||typeof b.allowJoin!=='boolean'||!Number.isSafeInteger(b.rev)||b.rev<0||!Array.isArray(b.friends)||b.friends.length>64||b.friends.some(x=>!HEX.test(x)||x===viewer))return response({error:'invalid_profile'},400);
   const name=cleanText(b.name,48);if(!name)return response({error:'invalid_name'},400);
   const prev=this.people.get(viewer);if(prev && prev.rev>b.rev)return response({error:'old_configuration'},409);
   if(prev && prev.rev===b.rev && Date.now()-prev.at<750)return response({error:'slow_down'},429);
   if(!prev && this.people.size>=1000){await this.prune();if(this.people.size>=1000)return response({error:'directory_full'},503);}
   let track=null,room=null;
   if(b.visibility!==0 && b.track!==null && b.track!==undefined){if(![0,1].includes(b.track.src)||!/^\d{1,39}$/.test(String(b.track.id)))return response({error:'invalid_track'},400);track={id:String(b.track.id),src:b.track.src,title:cleanText(b.track.title,180),artists:cleanText(b.track.artists,180)};}
   if(b.visibility!==0 && b.allowJoin && b.room){
    const r=b.room;if(!HEX.test(r.id||'')||!HEX.test(r.owner||'')||!HEX.test(r.reader||'')||!same((await hash(r.owner)).slice(0,32),r.id))return response({error:'invalid_room_owner'},403);
    room={id:r.id,reader:r.reader};
   }
   // Recheck configuration after asynchronous validation: old heartbeats must not undo a privacy change.
   if((this.people.get(viewer)?.rev||0)>b.rev)return response({error:'old_configuration'},409);
   const p={id:viewer,name,visibility:b.visibility,allowJoin:b.visibility!==0&&b.allowJoin,friends:[...new Set(b.friends)],track,room,paused:!!b.paused,holding:!!b.holding,rev:b.rev,at:Date.now()};
   this.people.set(viewer,p);await this.ctx.storage.put('p:'+viewer,p);await this.ctx.storage.setAlarm(Date.now()+PRESENCE_TTL);return response({ok:true});
  }
  if(request.method==='DELETE' && u.pathname==='/v1/activity/me'){
   this.people.delete(viewer);let keys=['p:'+viewer];for(const[id,t]of this.tickets)if(t.host===viewer||t.viewer===viewer){this.tickets.delete(id);keys.push('t:'+id);}await this.ctx.storage.delete(keys);return response({ok:true});
  }
  if(request.method==='GET' && u.pathname==='/v1/activity'){
   let cursor=Number(u.searchParams.get('cursor')||0);if(!Number.isSafeInteger(cursor)||cursor<0||cursor>1000)return response({error:'bad_cursor'},400);
   const visible=[...this.people.values()].filter(p=>p.id!==viewer&&this.visible(p,viewer)).sort((a,b)=>b.at-a.at||a.id.localeCompare(b.id));
   const entries=visible.slice(cursor,cursor+50).map(p=>({id:p.id,name:p.name,track:p.track,paused:p.paused,holding:p.holding,hosting:!!p.room,canJoin:this.allowed(p,viewer),friend:p.friends.includes(viewer)&&!!this.people.get(viewer)?.friends.includes(p.id),age:Math.max(0,Date.now()-p.at)/1000}));
   return response({ok:true,entries,total:visible.length,next:cursor+50<visible.length?cursor+50:null});
  }
  const jm=/^\/v1\/activity\/([a-f0-9]{32})\/join$/.exec(u.pathname);
  if(request.method==='POST' && jm){
   const p=this.people.get(jm[1]);if(p?.id===viewer||!this.allowed(p,viewer))return response({error:'join_not_allowed'},403);
   if(this.tickets.size>=2000){await this.prune();if(this.tickets.size>=2000)return response({error:'busy'},503);}
   const room=p.room;const state=await this.env.ROOMS.get(this.env.ROOMS.idFromName(room.id)).fetch(new Request('https:'+'//relay.invalid/v1/rooms/'+room.id,{headers:{authorization:'Bearer '+room.reader}}));
   if(!state.ok)return response({error:'host_unavailable'},410);
   if(!this.allowed(this.people.get(p.id),viewer)||this.people.get(p.id)?.room?.id!==room.id)return response({error:'join_not_allowed'},403);
   const ticket=crypto.randomUUID().replaceAll('-',''),t={host:p.id,viewer,room:room.id,exp:Date.now()+TICKET_TTL};this.tickets.set(ticket,t);await this.ctx.storage.put('t:'+ticket,t);await this.ctx.storage.setAlarm(Date.now()+PRESENCE_TTL);
   return response({ok:true,invite:'plavno://live/'+room.id+'/'+ticket});
  }
  const lm=/^\/v1\/live\/([a-f0-9]{32})$/.exec(u.pathname);
  if(request.method==='GET' && lm){
   const ticket=(request.headers.get('authorization')||'').replace(/^Bearer /,''),t=this.tickets.get(ticket),p=t&&this.people.get(t.host);
   if(!t||t.viewer!==viewer||t.room!==lm[1]||t.exp<Date.now()||!this.allowed(p,viewer)||p.room.id!==t.room)return response({error:'access_revoked'},403);
   const res=await this.env.ROOMS.get(this.env.ROOMS.idFromName(t.room)).fetch(new Request('https:'+'//relay.invalid/v1/rooms/'+t.room+u.search,{headers:{authorization:'Bearer '+p.room.reader}}));
   // A visibility/friendship/join change can happen during the room's long poll. Reauthorize before returning music metadata.
   const current=this.people.get(t.host);if(this.tickets.get(ticket)!==t||!this.allowed(current,viewer)||current.room?.id!==t.room)return response({error:'access_revoked'},403);
   t.exp=Date.now()+TICKET_TTL;await this.ctx.storage.put('t:'+ticket,t);return res;
  }
  return response({error:'not_found'},404);
 }
 async alarm(){await this.prune();if(this.people.size||this.tickets.size)await this.ctx.storage.setAlarm(Date.now()+PRESENCE_TTL);}
}
