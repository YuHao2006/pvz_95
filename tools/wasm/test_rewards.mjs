import assert from 'node:assert/strict';
import {authorizeReward,authorizeFullUnlock} from './game/rewards.js';
const bvid='BV1hV4P6PEDc',config={bypassBilibiliChecks:false,rewardVideoBvid:bvid};
let calls=0;
await authorizeReward({bypassBilibiliChecks:true},async()=>{++calls;throw Error('Offline contacted SDK')});
assert.equal(calls,0);
await authorizeReward(config,async()=>({getAuthorRelation:async()=>({status:'ok',data:{isAuthor:true}}),getVideoUserActions:async()=>{throw Error('Author should bypass coin lookup')}}));
const response=(coinCount,options={})=>({getAuthorRelation:async()=>({status:'ok',data:{isFollowing:true,isAuthor:false}}),getVideoUserActions:async req=>{assert.deepEqual(req.videos,[{bvid}]);return {status:'ok',items:[{bvid,status:'ok',coinCount,...options}]}}});
await authorizeReward(config,async()=>response(2));
for(const count of [0,1,undefined,null,'2',NaN])await assert.rejects(authorizeReward(config,async()=>response(count)),/两个币/);
await assert.rejects(authorizeReward(config,async()=>response(2,{bvid:'BV0000000000'})),/两个币/);
await assert.rejects(authorizeReward(config,async()=>response(2,{status:'denied'})),/两个币/);
for(const status of ['unsupported','denied','not_login'])await assert.rejects(authorizeReward(config,async()=>({getAuthorRelation:async()=>({status,data:{isAuthor:true}}),getVideoUserActions:async()=>({status,items:[{bvid,status:'ok',coinCount:2}]})})),/无法验证/);
await authorizeReward(config,async()=>({getAuthorRelation:async()=>{throw Error('Unavailable')},getVideoUserActions:async()=>({status:'ok',items:[{bvid,status:'ok',coinCount:2}]})}));
await authorizeReward(config,async()=>({getVideoUserActions:async()=>({status:'partial',items:[{bvid,status:'ok',coinCount:2}]})}));
await assert.rejects(authorizeReward({...config,rewardVideoBvid:''},async()=>response(2)),/BV/);
console.log('PASS: author or two coins on the exact configured BV; following, one coin, wrong video and failed statuses do not grant saves; offline calls no SDK');

const following=async()=>({status:'ok',data:{isFollowing:true}});
await authorizeFullUnlock({...config,unlockVideoBvid:''},async()=>({getAuthorRelation:following}));
await assert.rejects(authorizeFullUnlock(config,async()=>({getAuthorRelation:async()=>({status:'ok',data:{isFollowing:false}})})),/关注/);
const unlockVideoBvid='BV0000000001',videoConfig={...config,unlockVideoBvid};
await authorizeFullUnlock(videoConfig,async()=>({
 getAuthorRelation:async()=>({status:'ok',data:{isAuthor:true,isFollowing:false}}),
 getVideoUserActions:async()=>{throw Error('Author should not require video actions');}
}));
await assert.rejects(authorizeFullUnlock(videoConfig,async()=>({
 getAuthorRelation:async()=>({status:'not_login',data:{isAuthor:true}})
})),/无法验证/);
await assert.rejects(authorizeFullUnlock(videoConfig,async()=>({})),/无法验证/);
let hostChecks=0;
const missingToyId=()=>Error('[ToySDK] toy id not available on host');
await authorizeFullUnlock(videoConfig,async()=>({getAuthorRelation:async()=>{
 if(++hostChecks===1)throw missingToyId();
 return {status:'ok',data:{isAuthor:true}};
}}));
assert.equal(hostChecks,2);
await assert.rejects(authorizeFullUnlock(videoConfig,async()=>({getAuthorRelation:async()=>{
 throw missingToyId();
}})),{code:'TOY_HOST_ID_UNAVAILABLE'});
for(const liked of [false,true]){
 const check=authorizeFullUnlock(videoConfig,async()=>({getAuthorRelation:following,getVideoUserActions:async()=>({status:'ok',items:[{status:'ok',bvid:unlockVideoBvid,liked,favorited:true,coinCount:1}]})}));
 if(liked)await check;else await assert.rejects(check,/点赞/);
}
