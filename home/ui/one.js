'use strict'
/* one book: codes in it, his own words, and Gemini beside him when he asks */
Object.assign(P,{books:'الكتاب',dialect:'كتاب اللهجة',control:'السيطرة'})
{const o={};for(const k of ['books','dialect','train','talk','life','control'])o[k]=P[k];for(const k in P)if(!(k in o))o[k]=P[k];for(const k in P)delete P[k];Object.assign(P,o)}
const GOAL=3000,num=n=>n.toLocaleString('en')

const oldBooks=V.books
V.books=async n=>{if(open_)return book(n)
 const one=await go('one');S.one=one.id;const rest=S.books.filter(b=>b.id!==one.id)
 head(n,'الكتاب','كتاب واحد بتتعلم منه كيف تحكي. المعلومات بتنكتب أكواد، مثل {شغله} و{أبوها}، واللي وراها مكتوب بـ«الأعصاب» وبس.')
 n.append(E('div',{class:'box'},E('div',{class:'row'},E('div',{class:'grow'},E('b',{style:'font-size:20px'},one.name),' ',one.ready?E('span',{class:'tag go'},'صادر'):null,E('br'),E('small',{},`${num(one.lines)} رد منها، والهدف ${num(GOAL)}`)),B('افتح الكتاب',()=>{open_=one;return show('books')},'on')),E('div',{class:'bar',style:'margin-top:12px'},E('i',{style:`width:${Math.min(100,one.lines/GOAL*100)}%`}))))
 n.append(E('div',{class:'row'},B('اكتب قصة وقسّمها',()=>show('maker')),B('مواقف من Gemini',ideas),B('جمل متشابهة',alikes),B('كلماتي',swaps),B('افتح المجلد',()=>go('folder',{which:'books'}))))
 n.append(E('details',{style:'margin-top:26px'},E('summary',{},`كتبي القديمة (${rest.length})`),E('p',{},'«انقل للكتاب» بيضيف محادثاته لكتابك الواحد بدون تكرار. الملف القديم بيضل مكانه، وبيصير «مش جاهز» عشان ما يتدرب مرتين.'),
  E('div',{class:'list'},rest.map(b=>E('div',{},E('div',{class:'grow'},E('b',{},b.name),E('br'),E('small',{},`${lines(b.lines)}`)),E('span',{class:'tag '+(b.ready?'go':'')},b.moved?'انتقل':b.ready?'صادر':'مش جاهز'),b.moved?null:B('انقل للكتاب',async()=>{const r=await go('one_move',{id:b.id});toast(r.added?`انتقلت ${talks(r.added)}`:'كل محادثاته موجودة بالكتاب من قبل');await again()}),T('افتح',()=>{open_=b;return show('books')})))),
  E('div',{class:'row',style:'margin-top:12px'},B('أدخل ملف Word أو txt',()=>pickFile('.docx,.txt,.doc',true,async l=>{for(const x of l)await put('book',x);toast('دخل مع كتبك القديمة. اكبس «انقل للكتاب» إذا بدك إياه');await again()})))))}

async function alikes(){const r=await go('one_alike');ask('جمل متشابهة',E('div',{},E('p',{style:'margin-top:0'},r.groups.length?'هدول ردود منها شبه بعض. كل ما كثروا بتحفظ الجملة وبترجّعها. غيّر منهم بالكتاب، أو اتركهم.':'ما في ردود شبه بعض.'),r.groups.map(g=>E('div',{class:'box',style:'padding:10px 14px;margin-bottom:8px'},g.list.map(x=>E('div',{},x.text,' ',E('small',{},'سطر '+x.line)))))),null)}

/* codes */
function newCode(done){const k=E('input',{placeholder:'عصفورتها'}),v=E('input',{placeholder:'لولو. وإذا أكثر من وحدة: أزرق، أخضر'}),w=E('select',{},E('option',{value:''},'عنها هي'),E('option',{value:'1'},'عنك إنت'))
 ask('كود جديد',E('div',{},E('label',{},'اسم الكود'),k,E('label',{style:'margin-top:10px'},'لمين'),w,E('label',{style:'margin-top:10px'},'شو هو. بتقدر تتركه فاضي وتعبيه بعدين'),v,E('p',{},E('small',{},'الاسم بينكتب بالكتاب. اللي وراه بيضل على كمبيوترك وتلفونك بس.'))),'ضيفه',async()=>{S.codes=(await go('code',{name:k.value,value:v.value,his:!!w.value})).codes;await done()});k.focus()}

/* Gemini, through the maker that holds the key */
let gemF=null,gemN=0;const gemW={}
function gem(kind,text){return new Promise((ok,no)=>{const id=++gemN,send=()=>gemF.contentWindow.postMessage({gem:id,kind,text,codes:(S.codes||[]).map(c=>c.name)},location.origin);gemW[id]={ok,no};setTimeout(()=>{if(gemW[id]){delete gemW[id];no(Error('Gemini طوّل وما رد. جرّب كمان مرة.'))}},180000)
 if(gemF&&gemF.isConnected)return send();gemF=E('iframe',{src:'/maker.html',hidden:true,title:'Gemini'});gemF.onload=send;document.body.append(gemF)})}
addEventListener('message',e=>{if(e.origin!==location.origin||!e.data||!e.data.gemDone)return;const w=gemW[e.data.gemDone];if(!w)return;delete gemW[e.data.gemDone];e.data.error?w.no(Error(e.data.error)):w.ok(e.data.text)})
async function ideas(){toast('بسأل Gemini…');const t=await gem('ideas',''),l=t.split('\n').map(x=>x.replace(/^[\s\-•*\d.)]+/,'').trim()).filter(x=>x.length>6).slice(0,10)
 ask('مواقف تكتب عنها',E('div',{},E('p',{style:'margin-top:0'},'هدول أفكار بس. الحكي عليك.'),E('ul',{style:'padding-right:20px;margin:0'},l.map(x=>E('li',{},x)))),null)}

/* beside the editor: codes, what Gemini thinks, and words that are not his */
function beside(api){const box=E('div'),odd=E('div',{class:'row',style:'gap:6px;margin-top:8px'}),codes=E('div',{class:'row',style:'gap:6px;margin-top:10px'})
 const tag=(t,f,h)=>E('button',{class:'tag',style:'border:0;font:inherit;font-size:14px;cursor:pointer',title:h||'',onclick:f},t)
 const drawC=()=>codes.replaceChildren(E('small',{},'أكواد: '),...(S.codes||[]).map(c=>tag('{'+c.name+'}',()=>api.drop('{'+c.name+'}'),c.hers?'عنها':'عنك')),tag('+ كود جديد',()=>newCode(drawC)));drawC()
 const better=B('حسّنها بـGemini',async()=>{const was=api.talk();if(!was.trim())return toast('المحادثة فاضية');toast('بسأل Gemini…');const t=await gem('better',was);ask('اقتراح Gemini',E('div',{},E('p',{style:'margin-top:0'},'محادثتك ما تغيّرت. إذا عجبك، اكبس «حطه مكانها».'),E('pre',{style:'max-height:46vh;overflow:auto'},t)),'حطه مكانها',()=>api.put(t))}),
  check=B('افحصها',async()=>{const was=api.talk();if(!was.trim())return toast('المحادثة فاضية');toast('بسأل Gemini…');const t=await gem('check',was);ask('ملاحظات Gemini',E('pre',{},t),null)})
 box.append(codes,odd,E('div',{class:'row',style:'margin-top:8px'},better,check))
 let t=0;const see=()=>{clearTimeout(t);t=setTimeout(async()=>{if(!S.dialect){odd.replaceChildren();return}const r=await go('dialect_see',{text:api.talk()}).catch(()=>null);if(!r)return;const l=Object.entries(r.out);paintWords(api.rows(),l.map(x=>x[0]));odd.replaceChildren(...(l.length?[E('small',{},'مش بكتاب اللهجة: '),...l.slice(0,14).map(([w,x])=>x?tag(`${w} ← ${x}؟`,()=>{api.swap(w,x);see()},'اكبس عشان تبدّلها'):tag('+ '+w,async()=>{await go('dialect',{word:w});see()},'اكبس عشان تضيفها لكتاب اللهجة'))]:[]))},700)}
 return{box,see}}
function paintWords(root,l){if(!window.CSS||!CSS.highlights||!root)return;if(!l.length){CSS.highlights.delete('odd');return}const h=new Highlight,set=new Set(l),w=document.createTreeWalker(root,NodeFilter.SHOW_TEXT);for(let n;n=w.nextNode();)for(const m of n.data.matchAll(/[\p{L}\p{M}]+/gu))if(set.has(m[0])){const r=new Range;r.setStart(n,m.index);r.setEnd(n,m.index+m[0].length);h.add(r)}CSS.highlights.set('odd',h)}

/* his own words */
V.dialect=async n=>{const r=await go('dialect');head(n,'كتاب اللهجة','كلمات حكيكم. أي كلمة بالكتاب مش موجودة هون بتتلوّن، وإنت بتقرر. ما بينتغير إشي لحاله.')
 const a=E('textarea',{rows:18,style:'line-height:1.9',placeholder:'كل كلمة بسطر',onchange:e=>go('dialect',{text:e.target.value}).then(()=>toast('محفوظ')).catch(x=>toast(x.message))});a.value=r.text
 const on=E('input',{type:'checkbox',style:'width:20px;height:20px',checked:r.on,onchange:e=>go('dialect',{on:e.target.checked}).then(()=>toast(e.target.checked?'بيلوّن':'وقف التلوين'))})
 n.append(E('div',{class:'row'},B('اجمع الكلمات من كتبي',async()=>{await go('dialect',{gather:true});toast('انجمعت. امسح اللي ما بدك إياه');await again()},'on'),E('label',{style:'display:flex;gap:8px;align-items:center;margin:0'},on,'لوّن الكلمات اللي برّا القائمة')))
 if(r.odd.length)n.append(E('h3',{},'شكلها مش فلسطينية'),E('div',{class:'list'},r.odd.map(x=>E('div',{},E('span',{class:'grow'},E('b',{},x.word),` ← ${x.ours}`,' ',E('small',{},x.count===1?'مرة':x.count===2?'مرتين':x.count+' مرات')),B('بدّلها بكل الكتب',async()=>{await go('swap',{from:x.word,to:x.ours});toast('تبدّلت. بتقدر ترجعها من «كلماتي»');await again()}),T('هاي منا، خليها',async()=>{await go('dialect',{word:x.word});toast('انضافت للقائمة');await again()})))))
 n.append(E('h3',{},'الكلمات'),a,E('p',{},E('small',{},'«والبيت» و«بالبيت» بينحسبوا «بيت»، فما في داعي تكتبهم كلهم.')))}

/* what stands before her */
const SWITCH=[['his','معلوماتك إنت'],['hers','معلوماتها هي'],['bond','شو بينكم'],['day','يومها: وين هي هسا'],['time','التاريخ والساعة'],['sky','الطقس'],['news','الأخبار'],['pics','صورها الجديدة'],['plans','مواعيدك اللي حكيتلها عنها'],['asked','شو سألتك قبل وجاوبت'],['old','بتتذكر حكي قديم لما يلزم'],['feel','سطر شعورها',false],['light','جواب جاهز قدامها',false]]
const DIAL=[['recent','كم رسالة قديمة قدامها',54,6,54,1],['heat','قديش بتنوّع بكلامها',.7,.3,1.2,.05],['again','قديش بتبعد عن كلمات حكتها قبل شوي',.5,0,1.5,.1],['long','أطول رد (420 هو العادي)',420,60,600,20]]
V.control=async n=>{head(n,'السيطرة','كل إشي بينحط قدامها قبل ما ترد. اطفي اللي ما بدك إياه. بيوصل التلفون مع «حدّث»، وبدون تدريب.')
 const r=await go('nerve'),v=r.nerve,c=v.control||{},keep=async()=>{v.control=c;await go('nerve',{nerve:v})},val=(k,d)=>k in c?c[k]:d
 const all=async x=>{for(const k in c)delete c[k];Object.assign(c,x);await keep();toast('انحفظ. اكبس «حدّث» بصفحة التلفون');await again()}
 n.append(E('div',{class:'row',style:'margin-bottom:12px'},B('خام عالآخر',()=>ask('خام عالآخر؟','بينطفي كل إشي: ما بتعرف اسمك ولا الساعة ولا معلوماتها، وبيضل بس حكيكم والعقل لحاله. زر «رجّع زي ما كان» بيرجّع كل إشي.','اطفي الكل',()=>all({...Object.fromEntries(SWITCH.map(s=>[s[0],false])),again:0}))),B('رجّع زي ما كان',()=>all({}))))
 n.append(E('div',{class:'box'},SWITCH.map(([k,t,d=true])=>E('label',{style:'display:flex;gap:12px;align-items:center;margin:0;padding:9px 0;font-size:16px;color:var(--ink);cursor:pointer;border-bottom:1px solid var(--line)'},E('input',{type:'checkbox',style:'width:20px;height:20px',checked:val(k,d),onchange:e=>{c[k]=e.target.checked;keep().then(()=>toast('انحفظ')).catch(x=>toast(x.message))}}),t))))
 n.append(E('div',{class:'box'},DIAL.map(([k,t,d,lo,hi,step])=>{const o=E('b',{},String(val(k,d))),i=E('input',{type:'range',min:lo,max:hi,step,value:val(k,d),style:'padding:0','aria-label':t,oninput:()=>{o.textContent=i.value},onchange:()=>{c[k]=+i.value;keep().then(()=>toast('انحفظ')).catch(x=>toast(x.message))}});return E('div',{style:'padding:8px 0'},E('div',{class:'row'},E('span',{class:'grow'},t),o),i)}),E('p',{style:'margin-bottom:0'},E('small',{},'«بتنوّع» كثير عالي بيخربط حكيها. خليه حوالي 0.7، وجرّب شوي شوي.'))))
 n.append(E('p',{},E('small',{},'عشان تشوف بالزبط شو كان قدامها لأي رد: كبسة طويلة على رسالتها بالتلفون، وبعدها «شو كان قدامها؟».')))}

/* the nerves, each thing by its name */
function facts(h,hers,view,changed){const box=E('div'),set=(key,value)=>{h.cards=(h.cards||[]).filter(x=>x.key!==key);h.cards.push({key,value});return changed()}
 const draw=v=>box.replaceChildren(E('label',{style:'margin-top:14px'},hers?'هيك بتعرف حالها':'هيك بتعرفك'),E('div',{},v.facts.map(f=>{const a=E('input',{value:f.name,style:'max-width:170px',readonly:!f.own&&true,'aria-label':'الكود'}),b=E('input',{class:'grow',value:f.value,'aria-label':f.name,onchange:()=>set(f.key,b.value)});if(f.own)a.onchange=()=>{const k=a.value.trim();if(!k)return;h.cards=(h.cards||[]).filter(x=>x.key!==f.key);h.cards.push({key:f.key,value:''},{key:k,value:b.value});changed()};return E('div',{class:'row',style:'margin:6px 0;flex-wrap:nowrap'},a,b,T('شيلها',()=>set(f.key,'')))}),
   v.rest.map(t=>E('div',{class:'row',style:'margin:6px 0;flex-wrap:nowrap'},E('span',{class:'tag'},'بكلامك'),E('span',{class:'grow'},t)))),
  v.empty.length?E('div',{class:'row',style:'gap:6px;margin-top:8px'},E('small',{},'فاضي: '),v.empty.map(x=>E('button',{class:'tag',style:'border:0;font:inherit;font-size:14px;cursor:pointer',onclick:()=>{const i=E('input');ask(x.name,i,'احفظ',()=>set(x.key,i.value));i.focus()}},x.name))):null,
  T('+ كود جديد',()=>{const k=E('input',{placeholder:hers?'عصفورتها':'سيارته'}),i=E('input',{placeholder:'إذا أكثر من وحدة حط بينهم فاصلة'});ask('كود جديد',E('div',{},E('label',{},'اسمه'),k,E('label',{style:'margin-top:10px'},'شو هو'),i),'ضيفه',()=>{if(k.value.trim()&&i.value.trim())return set(k.value.trim(),i.value)});k.focus()}));draw(view);return{box,draw}}

/* his designs */
async function myDesigns(){const r=await go('designs'),box=E('div');box.append(E('h3',{},'تصاميمي'),r.list.length?E('div',{class:'list'},r.list.map(d=>E('div',{style:'flex-wrap:wrap'},d.thumb?E('img',{src:'/file/design/'+encodeURIComponent(d.name)+'/'+encodeURIComponent(d.thumb),alt:'',loading:'lazy',style:'width:56px;height:68px;object-fit:cover;border-radius:9px'}):null,E('div',{class:'grow',style:'min-width:200px'},E('b',{},d.name.replace(/ \d{4}-\d\d-\d\d \d\d-\d\d-\d\d$/,'')),E('br'),E('small',{},day(d.at))),B('البرومبت',async()=>{const p=await go('design_prompt',{name:d.name});ask('البرومبت',E('div',{},[['ChatGPT',p.gpt],['Gemini',p.gemini]].map(([t,x])=>E('details',{open:t==='ChatGPT'},E('summary',{},t),E('pre',{dir:'auto'},x),B('انسخه',()=>copy(x),'on')))),null)}),B('افتح المجلد',()=>go('design_open',{name:d.name})),T('احذف',()=>ask('تحذف التصميم؟','بينتقل لـ«نسخ احتياطية»، مجلد «تصاميم محذوفة».','احذف',async()=>{await go('design_drop',{name:d.name});await again()}))))):E('p',{class:'lead'},'كل تصميم بتجهّز مجلده بيبيّن هون.'));return box}
const oldDesign=V.design;V.design=async n=>{await oldDesign(n);if(!job_){const d=await myDesigns(),w=n.querySelector('h3');w?w.before(d):n.append(d)}}
