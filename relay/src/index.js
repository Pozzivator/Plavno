import {HEX,TTL,STALE,MAX,response,hash,same,boundedJson,cleanState} from './shared.js';
import {ActivityDirectory} from './activity.js';
export {ActivityDirectory};
export default {
 async fetch(request,env){
  const url=new URL(request.url);
  if(url.pathname==='/health' && request.method==='GET')return response({ok:true,service:'plavno-listen-relay',v:1});
  if(url.pathname==='/v1/activity'||url.pathname.startsWith('/v1/activity/')||url.pathname.startsWith('/v1/live/'))return env.DIRECTORY.get(env.DIRECTORY.idFromName('directory-v1')).fetch(request);
  const m=/^\/v1\/rooms\/([a-f0-9]{32})$/.exec(url.pathname);
  if(!m||!['GET','PUT','DELETE'].includes(request.method))return response({error:'not_found'},404);
  // Only a dedicated random namespace; no public room listing or generic proxy endpoint.
  const id=env.ROOMS.idFromName(m[1]);return env.ROOMS.get(id).fetch(request);
 }
};
export class ListeningRoom {
 constructor(ctx,env){this.ctx=ctx;this.waiters=new Set();this.room=null;ctx.blockConcurrencyWhile(async()=>{this.room=await ctx.storage.get('room')||null;});}
 current(wait=0){
  if(!this.room)return response({error:'closed'},410);
  const age=Date.now()-this.room.at;
  if(age>STALE)return response({error:'host_disconnected'},503);
  return response({...this.room.state,rev:this.room.rev,age:Math.max(0,age)/1000,wait:wait/1000});
 }
 wake(){for(const w of this.waiters)w();this.waiters.clear();}
 async fetch(request){
  const url=new URL(request.url);const key=(request.headers.get('authorization')||'').replace(/^Bearer /,'');
  if(!HEX.test(key))return response({error:'unauthorized'},401);
  const digest=await hash(key);
  if(request.method==='PUT'){
   if(!same(digest.slice(0,32),url.pathname.split('/').pop()))return response({error:'unauthorized'},401);
   const read=request.headers.get('x-plavno-listener-key');
   if(!HEX.test(read||'')||same(key,read))return response({error:'bad_keys'},400);
   if(this.room && !same(digest,this.room.owner))return response({error:'unauthorized'},401);
   let state;try{state=cleanState(await boundedJson(request));}catch{return response({error:'invalid_state'},400);}
   // Recheck after await: a second simultaneous first write cannot steal the room.
   if(this.room && !same(digest,this.room.owner))return response({error:'unauthorized'},401);
   const readDigest=await hash(read);
   if(this.room && !same(digest,this.room.owner))return response({error:"unauthorized"},401);
   if(this.room && !same(readDigest,this.room.reader))return response({error:'listener_key_changed'},409);
   this.room={owner:digest,reader:readDigest,state,at:Date.now(),rev:(this.room?.rev||0)+1};
   await this.ctx.storage.put('room',this.room);await this.ctx.storage.setAlarm(Date.now()+TTL);
   this.wake();return response({ok:true,rev:this.room.rev});
  }
  if(!this.room)return response({error:'closed'},410);
  if(request.method==='DELETE'){
   if(!same(digest,this.room.owner))return response({error:'unauthorized'},401);
   this.room=null;await this.ctx.storage.deleteAll();this.wake();return response({ok:true});
  }
  if(!same(digest,this.room.reader))return response({error:'unauthorized'},401);
  const after=Number(url.searchParams.get('after')||0);
  if(!Number.isSafeInteger(after)||after<0)return response({error:'bad_revision'},400);
  if(this.room.rev>after||Date.now()-this.room.at>STALE)return this.current();
  if(this.waiters.size>=12)return response({error:'room_full'},429);
  const start=Date.now();
  await new Promise(resolve=>{let timer;const done=()=>{clearTimeout(timer);this.waiters.delete(done);resolve();};this.waiters.add(done);timer=setTimeout(done,10000);});
  return this.current(Date.now()-start);
 }
 async alarm(){if(this.room&&Date.now()-this.room.at<TTL){await this.ctx.storage.setAlarm(this.room.at+TTL);return;}this.room=null;await this.ctx.storage.deleteAll();this.wake();}
}
