// Plavno room relay: HTTPS long-poll, separate host/listener capabilities, no audio or accounts.
export const HEX=/^[a-f0-9]{32}$/;
export const TTL=180000, STALE=14000, MAX=24000;
export const response=(obj,status=200)=>new Response(JSON.stringify(obj),{status,headers:{'content-type':'application/json; charset=utf-8','cache-control':'no-store, private','x-content-type-options':'nosniff'}});
export const hash=async s=>Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',new TextEncoder().encode(s))),x=>x.toString(16).padStart(2,'0')).join('');
export const same=(a,b)=>{if(!a||!b||a.length!==b.length)return false;let d=0;for(let i=0;i<a.length;i++)d|=a.charCodeAt(i)^b.charCodeAt(i);return d===0;};
export async function boundedJson(request){
 let total=0,parts=[]; const reader=request.body?.getReader(); if(!reader)throw Error('body');
 for(;;){const {done,value}=await reader.read();if(done)break; total+=value.length;if(total>MAX){await reader.cancel();throw Error('large');}parts.push(value);}
 const all=new Uint8Array(total);let at=0;for(const p of parts){all.set(p,at);at+=p.length;}return JSON.parse(new TextDecoder().decode(all));
}
export function cleanState(s){
 if(!s||s.v!==1||!Number.isFinite(s.pos)||s.pos<0||s.pos>86400||typeof s.paused!=='boolean'||typeof s.holding!=='boolean'||![0,1].includes(s.src))throw Error('state');
 if(s.track!==null && (!s.track||typeof s.track!=='object'||!/^\d{1,39}$/.test(String(s.track.id))))throw Error('track');
 // The desktop parser accepts service IDs, never peer-supplied audio/file URLs.
 return {v:1,pos:s.pos,paused:s.paused,holding:s.holding,src:s.src,track:s.track};
}
