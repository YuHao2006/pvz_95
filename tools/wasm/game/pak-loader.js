async function copyPakPart(part, output, resolveAsset) {
 const response = await fetch(resolveAsset(part.path));
 if (!response.ok || !response.body) throw Error('资源下载失败：'+part.path+' '+response.status);
 const reader = response.body.getReader();
 let received = 0, range = 0;
 try {
  for (;;) {
   const {value, done} = await reader.read();
   if (done) break;
   const end = received + value.length;
   while (range < part.ranges.length) {
    const [source, target, length] = part.ranges[range];
    if (source >= end) break;
    const first = Math.max(source, received);
    const last = Math.min(source + length, end);
    if (last > first) output.set(value.subarray(first - received, last - received), target + first - source);
    if (last < source + length) break;
    ++range;
   }
   received = end;
  }
  if (received !== part.bytes || range !== part.ranges.length) throw Error('资源文件不完整：'+part.path);
 } finally {
  reader.releaseLock();
 }
}

export async function loadPak(spec, resolveAsset = name => './' + name) {
 if (typeof spec === 'string') {
  const response = await fetch(resolveAsset(spec));
  if (!response.ok) throw Error('资源下载失败：'+response.status);
  return new Uint8Array(await response.arrayBuffer());
 }
 const output = new Uint8Array(spec.bytes);
 await Promise.all(spec.parts.map(part => copyPakPart(part, output, resolveAsset)));
 return output;
}
