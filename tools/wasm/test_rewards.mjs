import assert from 'node:assert/strict';
import {authorizeReward,authorizeFollower} from './game/rewards.js';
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

for(const data of [{isFollowing:true},{isAuthor:true}]){
 await authorizeFollower(async()=>({getAuthorRelation:async()=>({status:'ok',data})}));
}
await assert.rejects(authorizeFollower(async()=>({getAuthorRelation:async()=>({status:'ok',data:{isFollowing:false}})})),/请先关注/);
await assert.rejects(authorizeFollower(async()=>({getAuthorRelation:async()=>({status:'not_login',data:{isFollowing:true}})})),/无法验证/);
await assert.rejects(authorizeFollower(async()=>({})),/B 站 Toy/);
let hostAttempts=0;
await authorizeFollower(async()=>({getAuthorRelation:async()=>{
 if(++hostAttempts===1)throw Error('Toy ID not available on host');
 return {status:'ok',data:{isAuthor:true}};
}}));
assert.equal(hostAttempts,2);
console.log('PASS: frame-rate changes require verified follow status or the author account');
