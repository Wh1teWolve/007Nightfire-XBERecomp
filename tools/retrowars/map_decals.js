// Local decal edits use coordinates in the original atlas. Anything without
// a specific edit, including the Khali exhibition brochures, passes through.
const mapDecalEdits={
 'fm101/under_signboard02.dds': [512,512,({ctx,type,rule,random})=>{
   // A station-thriller one-sheet, within the original lower panel.
   const x=9,y=259,w=457,h=249;
   ctx.save();ctx.beginPath();ctx.rect(x,y,w,h);ctx.clip();
   rule(x,y,w,h,'#222425');
   const haze=ctx.createRadialGradient(343,395,9,343,395,149);
   haze.addColorStop(0,'#9b7955');haze.addColorStop(.28,'#6e6555');
   haze.addColorStop(.58,'#414849');haze.addColorStop(1,'#222425');
   rule(x,y,w,h,haze);
   for(let i=0;i<5;i++){
     ctx.beginPath();ctx.ellipse(344,405,55+i*20,77+i*24,0,Math.PI,0);
     ctx.strokeStyle=i%2?'#60605a':'#2e302e';ctx.lineWidth=1+i*1.6;ctx.stroke();
   }
   ctx.fillStyle='#25292a';
   ctx.beginPath();ctx.moveTo(252,508);ctx.lineTo(326,410);ctx.lineTo(366,410);ctx.lineTo(453,508);ctx.fill();
   for(let i=1;i<=13;i++){
     const distance=(i/13)**2;
     rule(345-68*distance,412+92*distance,12+134*distance,1+3*distance,'#49433c');
   }
   for(const end of [270,424]){
     ctx.beginPath();ctx.moveTo(end,508);ctx.lineTo(end<344?330:359,410);
     ctx.strokeStyle='#928178';ctx.lineWidth=2.5;ctx.stroke();
   }
   const train=ctx.createLinearGradient(319,351,369,420);
   train.addColorStop(0,'#514740');train.addColorStop(.51,'#303332');train.addColorStop(1,'#191d1e');
   ctx.beginPath();ctx.roundRect(318,352,55,77,[13,13,5,5]);ctx.fillStyle=train;ctx.fill();
   rule(324,365,18,19,'#222727');rule(346,365,19,19,'#222727');rule(324,389,41,3,'#81634d');
   for(const lamp of [328,362]){
     const glow=ctx.createRadialGradient(lamp,407,0,lamp,407,17);
     glow.addColorStop(0,'#f5dab0');glow.addColorStop(.19,'#dfba80');glow.addColorStop(1,'#d7ad6900');
     rule(lamp-17,390,34,34,glow);
   }
   type('PLATFORM',132,347,34,196,'#c5b797','Georgia');
   type('ZERO',132,409,63,193,'#dbcaac','Georgia');
   rule(38,425,188,1,'#9c7450');
   type('A NIGHT TRAIN THRILLER',132,446,11,190,'#b1aa97');
   ctx.strokeStyle='#84705a';ctx.lineWidth=1;ctx.strokeRect(x+4,y+4,w-8,h-8);
   // Grime gathers under fasteners and runs down in irregular vertical streaks.
   for(let i=0;i<235;i++){
     const px=x+random()*w,py=y+(random()**2)*h;
     const length=8+random()**2*157,width=.5+random()**3*9;
     const drip=ctx.createLinearGradient(px,py,px,py+length);
     const pigment=random()<.62?'113,58,32':'27,21,17';
     drip.addColorStop(0,'rgba('+pigment+','+(.13+random()*.51)+')');
     drip.addColorStop(1,'rgba('+pigment+',0)');
     rule(px,py,width,length,drip);
   }
   for(let i=0;i<1100;i++){
     const px=x+random()*w,py=y+random()*h;
     if(Math.min(px-x,x+w-px,py-y,y+h-py)>5+random()**4*30)continue;
     ctx.globalAlpha=.12+random()*.5;
     rule(px,py,.5+random()*3,.5+random()*4,random()<.63?'#5e381f':'#a08b69');
   }
   ctx.restore();
 }],
 'bloc/poster_victory.dds':[256,256,({ctx,type,rule})=>{
   // Original recruitment artwork sized to the existing paper decal.
   rule(33,0,192,256,'#927959');rule(40,8,178,240,'#b59a6b');
   type('FIELD',128,55,33,156,'#472e24');
   type('SERVICE',128,88,33,156,'#472e24');
   ctx.fillStyle='#514838';ctx.beginPath();
   for(const [x,y] of [[58,186],[125,101],[197,186],[160,186],[123,138],[86,186]])ctx.lineTo(x,y);
   ctx.fill();
   rule(65,195,126,2,'#70513b');
   type('RECRUITMENT OFFICE',128,222,13,156,'#472e24');
   type('ENQUIRE WITHIN',128,239,9,147,'#472e24');
 }],
 'bloc/ad_m249.dds':[256,128,({ink,type})=>{
   ink(173,104,75,16,'#a58760',3);
   type('7500 CREDITS',210,116,9,65,'#f3dbb3');
 }],
 'fm105/fm105_a02.dds':[256,256,({ctx,ink,type})=>{
   // Only the blue word on the tag is a game reference.
   ctx.save();ctx.translate(229,77);ctx.rotate(.31);
   ink(-23,-7,44,13,'#935853',2);
   type('TAKE',-1,4,11,34,'#c8af97');ctx.restore();
 }],
 'fm105/fm105_niu.dds':[512,512,({ink,type})=>{
   ink(431,15,77,19,'#12251a',1);
   type('SECTOR  04',470,31,16,63,'#9cc290');
 }],
 'event/ob_mas_banner.dds':[512,512,({ink,type})=>{
   ink(322,207,146,34,'#661e14',5);
   type('WINTER GAMES',395,231,20,124,'#dbad6c','Georgia');
   ink(28,302,165,31,'#ebe5dc',3);
   type('ANNUAL',111,327,29,150,'#39332c','Georgia');
 }],
 'event/decal_christmas_02.dds':[256,128,({ctx,ink,type})=>{
   ctx.save();ctx.translate(174,68);ctx.rotate(-.27);
   ink(-20,-14,40,22,'#151c13',1);
   type('01',0,4,18,26,'#7b9d4e');ctx.restore();
 }],
 'event/evesisc.dds':[256,128,({ink,type})=>{
   ink(36,30,99,69,'#122b2b',6);
   type('FOOD',86,57,20,84,'#c3d0be','Georgia');
   type('DRIVE',86,80,20,84,'#c3d0be','Georgia');
 }],
 'factory_map/dream_sign.dds':[256,256,({ink,type,rule})=>{
   ink(15,86,227,153,'#803735',10);
   type('DOCKS',128,163,40,196,'#c9b9a2');
   rule(56,175,144,2,'#c9b9a2');
   type('FREIGHT TERMINAL',128,196,13,157,'#c9b9a2');
 }],
 'factory_map/jindo_sign.dds':[256,256,({ctx,type,rule,random})=>{
   // Painted berth marker, fitted to the upper fascia of the original mesh.
   const paint=ctx.createLinearGradient(0,49,0,135);
   paint.addColorStop(0,'#313e42');paint.addColorStop(.46,'#26383c');paint.addColorStop(1,'#182627');
   rule(18,50,231,84,paint);
   ctx.strokeStyle='#7d8171';ctx.lineWidth=1;ctx.strokeRect(21,53,225,78);
   ctx.strokeStyle='#aaa18a';ctx.lineWidth=2;
   ctx.beginPath();ctx.moveTo(33,113);ctx.lineTo(49,113);ctx.lineTo(49,72);
   ctx.lineTo(78,72);ctx.lineTo(78,100);ctx.moveTo(49,72);ctx.lineTo(40,84);
   ctx.moveTo(78,72);ctx.lineTo(89,84);ctx.moveTo(42,105);ctx.lineTo(86,105);ctx.stroke();
   rule(58,91,12,10,'#aaa18a');rule(63,73,1,18,'#aaa18a');
   type('NORTH QUAY',161,89,23,147,'#c3b9a2');
   rule(93,96,134,1,'#948167');
   type('CARGO TERMINAL',160,114,11,132,'#b1a68d');
   ctx.save();ctx.beginPath();ctx.rect(18,50,231,84);ctx.clip();
   for(let i=0;i<1500;i++){
     const px=18+random()*231,py=50+random()*84;
     ctx.globalAlpha=.06+random()*.19;
     rule(px,py,.5+random()*2,.5+random()*3,random()<.56?'#121c1d':'#b09a75');
   }
   for(const [px,py] of [[26,58],[239,58],[26,126],[239,126]]){
     ctx.globalAlpha=.52;rule(px-2,py-2,4,4,'#352623');
     ctx.globalAlpha=.22;rule(px,py+2,1.8,9,'#74452f');
   }
   ctx.restore();
 }],
 'fm201/d_poster01_fm201.dds':[256,256,({ink,type})=>{
   ink(44,219,157,13,'#6b392a',2);
   type('RECRUITMENT OFFICE',123,229,9,134,'#c7ad88');
 }],
 'fm302/fm302_aptext01.dds':[256,256,({ink,type})=>{
   ink(50,0,197,129,'#53463a',4);
   ink(6,134,182,26,'#504134',3);
   type('04',149,120,143,182,'#d8ccba');
   type('OIL COMPANY',96,156,22,171,'#973424');
 }],
 'fm302/fm302_aptext02.dds':[256,256,({ink,type})=>{
   ink(181,88,74,75,'#a49a87',3);
   type('B',217,151,66,55,'#252426');
 }],
 'fm302/fm302_aptext06.dds':[128,256,({ink,type})=>{
   ink(0,123,128,133,'#6c6b61',8);
   type('05',64,216,82,108,'#c9c4ae');
 }],
 'ravello/sm_info.dds':[256,256,({ink,type})=>{
   ink(14,53,228,52,'#ae9068',4);type('CENTRE',128,100,55,207,'#542c11');
   ink(63,180,134,57,'#66896a',3);type('PORT',128,229,53,130,'#152c15');
 }],
 'fm302/dreflag_f02.dds':[128,128,({ctx,rule,type})=>{
   ctx.beginPath();ctx.arc(64,64,62,0,Math.PI*2);ctx.clip();
   rule(0,0,128,128,'#d7c77f');
   ctx.beginPath();ctx.arc(64,64,54,0,Math.PI*2);ctx.fillStyle='#443e31';ctx.fill();
   type('04',64,84,58,87,'#d7c77f');
 }],
 'rp2/niuflag_f01.dds':[128,256,({ink,type})=>{
   ink(35,46,61,14,'#102620',1);type('UNIT  02',65,58,12,52,'#829785');
   ink(3,65,122,87,'#0b3429',5);type('02',64,132,67,81,'#7b9b87');
 }]
};
window.mapPosterTexture=(path,image)=>{
 const key=path.toLowerCase().split('?')[0].replace(/^texture\//,'');
 const edit=mapDecalEdits[key];if(!edit)return image;
 const [w,h,paint]=edit,canvas=document.createElement('canvas');
 canvas.width=image.width;canvas.height=image.height;
 const ctx=canvas.getContext('2d');ctx.drawImage(image,0,0);
 // Preserve the texture's existing transparency, including chipped edges.
 ctx.globalCompositeOperation='source-atop';
 ctx.scale(canvas.width/w,canvas.height/h);
 const rule=(x,y,a,b,color)=>{ctx.fillStyle=color;ctx.fillRect(x,y,a,b)};
 // Soften the borders against weathered paper and retain a little print grain.
 let seed=903;
 const random=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296);
 function ink(x,y,a,b,color,edge){
   ctx.save();
   for(let i=edge;i>=0;i--){
     ctx.globalAlpha=i?1/(i+2):1;
     rule(x-i,y-i,a+2*i,b+2*i,color);
   }
   for(let i=0;i<a*b*.24;i++){
     ctx.globalAlpha=.02+random()*.12;
     rule(x+random()*a,y+random()*b,1,1+random()*1.5,random()<.45?'#d8bc8d':'#120f0a');
   }
   ctx.restore();
 }
 function type(text,x,y,size,width,color,font='Arial'){
   ctx.save();ctx.font='900 '+size+'px '+font;ctx.textAlign='center';
   ctx.fillStyle=color;ctx.fillText(text,x,y,width);ctx.restore();
 }
 paint({ctx,ink,type,rule,random});
 const posterArea={
   'fm101/under_signboard02.dds':[8,258,460,252],
   'bloc/poster_victory.dds':[33,0,192,256]
 }[key];
 if(posterArea){
   const [x,y,a,b]=posterArea;
   ctx.save();ctx.beginPath();ctx.rect(x,y,a,b);ctx.clip();
   for(let i=0;i<a*b*.27;i++){
     const opacity=.07+random()*.27;
     const px=x+a*random(),py=y+b*random();
     const wear=key.startsWith('fm101/')?.34+.66*(.5+.5*Math.sin(px*.057+Math.cos(py*.038))):1;
     ctx.globalAlpha=opacity*wear;
     rule(px,py,.4+random()*2,.4+random()*2,random()<.63?'#241b13':'#dfceac');
   }
   for(let i=0;i<70;i++){
     ctx.globalAlpha=.05+random()*.11;
     rule(x+a*random(),y+b*random(),1+random()*1.5,2+random()*37,'#37261a');
   }
   ctx.restore();
 }
 if(key.startsWith('fm302/')){
   // Match the distressed ink on the refinery's painted stencils.
   const area={
     'fm302/fm302_aptext01.dds':[0,0,256,162],
     'fm302/fm302_aptext02.dds':[181,88,74,75],
     'fm302/fm302_aptext06.dds':[0,123,128,133],
     'fm302/dreflag_f02.dds':[0,0,128,128]
   }[key];
   const [x,y,a,b]=area;
   for(let i=0;i<a*b*.27;i++){
     ctx.globalAlpha=.12+random()*.42;
     rule(x+a*random(),y+b*random(),random()*2,1+random()*2,random()<.58?'#34291f':'#a59379');
   }
 }
 return canvas;
};
