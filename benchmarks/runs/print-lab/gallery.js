'use strict';
const $ = id => document.getElementById(id);
const labels = {solo:'One artist',team:'Original team',refined:'Refinement team'};
const titles = {hummingbird:'Clockwork in flight',tiger:'Through the leaves',astronaut:'Orbital repairs',reef:'Beneath the surface',violin:'The violin maker'};
const subjects = Object.keys(prints);
const arms = Object.keys(labels);
const fmt = x => x.toLocaleString('en-US');
const stages = ['Composition','Character','Setting','Finish'];
const key = 'image-flow.prints.v1';
let subject = subjects[0], mode = 'budget', arm = 'refined', stage = 1, artist = 1;
let votes = {}, open = false;
const orders = {};
const id = () => subject+'-'+mode;
const entry = () => prints[subject];
const panel = () => entry().panel[mode];
function unavailable() {
  $('storage').textContent='Browser storage unavailable. Export your choices before closing this page.';
}
try { votes = JSON.parse(localStorage.getItem(key)) || {}; } catch { unavailable(); }
function save() {
  try { localStorage.setItem(key,JSON.stringify(votes)); } catch { unavailable(); }
}
function node(tag,text,cls) {
  const el=document.createElement(tag);
  if (text!=null) el.textContent=text;
  if (cls) el.className=cls;
  return el;
}
function button(label,fn,state) {
  const el=node('button',label);
  if (state!=null) el.setAttribute('aria-pressed',state);
  el.onclick=fn;
  return el;
}
function tabs(target,items,active,fn) {
  $(target).replaceChildren(...Object.entries(items).map(([k,label])=>button(label,()=>fn(k),String(active)===k)));
}
function path(a,n,i,suffix='') {
  return subject+'/'+a+'-'+n+(a==='solo'?'':'-'+i)+suffix+'.webp';
}
function preview(src,label) {
  const b=button('',()=>{
    $('caption').textContent=label+' · Click the image to zoom';
    $('large').src=src;
    $('large').className='';
    document.querySelector('dialog').showModal();
    $('pan').scrollTo(0,0);
  });
  b.className='image';
  const img=node('img');
  img.src=src; img.alt=label;
  b.append(img);
  return b;
}
function order() {
  if (!orders[id()]) {
    const list=arms.slice();
    for(let i=list.length-1;i>0;i--) {
      const j=Math.floor(Math.random()*(i+1));
      [list[i],list[j]]=[list[j],list[i]];
    }
    orders[id()]=list;
  }
  return orders[id()];
}
function switchView() {
  open=Boolean(votes[id()]);
  arm='refined';
  stage=panel().picks[arm].stage;
  artist=panel().picks[arm].winner;
  draw();
}
function draw() {
  const current=votes[id()];
  const data=entry();
  $('title').textContent=titles[subject];
  $('brief').textContent=data.brief;
  $('progress').textContent=Object.keys(votes).length+' / '+(2*subjects.length)+' picks';
  $('edition').textContent='Blind comparison  /  0'+(1+subjects.indexOf(subject))+' of 0'+subjects.length;
  const names=Object.fromEntries(subjects.map(s=>[s,s==='violin'?'Violin maker':s[0].toUpperCase()+s.slice(1)]));
  tabs('subjects',names,subject,s=>{subject=s;switchView();});
  tabs('modes',{budget:'Same token limits',full:'Full runs'},mode,m=>{mode=m;switchView();});
  $('reveal').textContent=open?'Hide identities':'Reveal artists & jury';
  $('choices').replaceChildren();
  order().forEach((a,j)=>{
    const pick=panel().picks[a], selected=current?.approach===a;
    const letter='ABC'[j], label=open?labels[a]:'Print '+letter;
    const fig=node('figure');
    fig.append(preview(path(a,pick.stage,pick.winner),label));
    const caption=node('figcaption');
    const choose=button(selected?'Your pick':'Pick '+letter,()=>{
      votes[id()]={subject,mode,approach:a,why:current?.approach===a?current.why:''};
      save(); open=true; draw();
    },selected);
    choose.className='choice';
    caption.append(node('strong',label,selected?'picked':''),choose);
    fig.append(caption);
    if (open) {
      fig.append(node('div',panel().score.first[a]+' of 5 first choices  ·  Round '+pick.stage+' of '+data.steps[a].length,'cost'),
        node('div',fmt(pick.output)+' output  ·  '+fmt(pick.total)+' total tokens','cost'));
    }
    $('choices').append(fig);
  });
  $('note').hidden=!current;
  $('why').value=current?.why||'';
  $('help').textContent=(mode==='budget'?
    'Last complete round within 20,000 output and 900,000 total tokens, including cached input and retries.':
    'Final prints after all rounds. Each workflow used a different amount of time and tokens.')+
    ' Click a print to enlarge it. Pick a favorite to reveal the artists.';
  $('results').hidden=$('studio').hidden=!open;
  if (!open) return;
  const jury=node('details');
  jury.append(node('summary','Five independent jurors picked '+labels[panel().score.winner].toLowerCase()+' · See every ballot'));
  panel().ballots.forEach((v,j)=>{
    jury.append(node('p','Juror '+(j+1)+' · '+v.rank.map(a=>labels[a]).join(' › '),'tag'),node('p',v.reason));
  });
  const methods=node('details');
  methods.append(node('summary','How the comparison works'),
    node('p','One artist developed one drawing over four stages. The original team voted on five competing edits at each of those stages. Both used a fixed palette and flat shapes.'),
    node('p','The refinement team used free colors, curves, gradients and brushes. Five artists each revised their own draft. Five specialist critics chose among the corrected prints. Three generations were drawn. The astronaut and violin maker coordinators also saw notes from the first two subjects.'),
    node('p','Each comparison used five fresh blind jurors. First choices decide the winner, with rank sums and then a predetermined order breaking ties. The limits apply at completed rounds. Full runs include all retries and extra work. The separate evaluation jury is excluded. This trial compares whole workflows and cannot isolate the effect of any single change.'));
  $('results').replaceChildren(jury,methods);
  processView();
}
function processView() {
  const data=entry();
  const steps=data.steps[arm];
  const row=data.rounds[arm]?.[stage-1];
  tabs('arms',labels,arm,a=>{
    arm=a; stage=panel().picks[a].stage; artist=panel().picks[a].winner; processView();
  });
  const stagesNav=node('nav');
  steps.forEach((s,i)=>stagesNav.append(button(arm==='refined'?'Generation '+s.stage:stages[i],()=>{
    stage=s.stage;artist=s.winner;processView();
  },stage===s.stage)));
  const link=node('a','Download drawing record ↓');
  link.href=subject+'/'+arm+'.json'; link.download=subject+'-'+arm+'.json';
  $('stages').replaceChildren(stagesNav,link);
  const strip=$('candidates'), trail=$('trail'), grid=$('processImages'), critics=$('critic');
  [strip,trail,grid,critics].forEach(e=>e.replaceChildren());
  strip.hidden=!row;
  const stats=steps[stage-1];
  trail.append(node('p',fmt(stats.output)+' output tokens · '+fmt(stats.total)+' total through this round','tag'));
  function frame(a,n,i,title,suffix='') {
    const f=node('figure');
    f.append(preview(path(a,n,i,suffix),title),node('figcaption',title)); grid.append(f);
  }
  if(!row) {
    if(stage>1) frame(arm,stage-1,null,'Before');
    frame(arm,stage,null,stages[stage-1]);return;
  }
  row.plan.directions.forEach((d,j)=>{
    const i=j+1;
    const b=button((i===row.score.winner?'★ ':'')+'Print '+i+' · '+row.score.votes[j]+'/5',()=>{
      artist=i;processView();
    },i===artist);
    const img=node('img');
    img.alt='Candidate '+i; img.src=path(arm,stage,i); b.prepend(img); strip.append(b);
  });
  trail.append(node('h3','Print '+artist+(artist===row.score.winner?' · Jury winner':'')),
    node('p',row.plan.directions[artist-1]));
  if(arm==='refined') {
    if(stage>1) {
      const map=row.sources[artist-1];
      trail.append(node('p','Inherited from the previous generation · '+Object.entries(map).map(([k,n])=>k+' '+n).join(' / '),'cost'));
      if(artist>=4 && !row.checks[artist-4].accepted) trail.append(node('p','The proposed mix failed the overlap check. The original subject was retained.'));
      frame(arm,stage,artist,'Inherited layers','-seed');
    }
    frame(arm,stage,artist,'Draft before self-review','-draft');
    trail.append(node('p','Artist’s diagnosis · '+row.issues[artist-1]));
  } else if(stage>1) frame(arm,stage-1,steps[stage-2].winner,'Previous winner');
  frame(arm,stage,artist,arm==='team'?'Proposed edit':'After self-review');
  const notes=node('details');
  notes.append(node('summary','Coordinator’s plan and five reviews'),node('p',row.plan.keep));
  if(row.targets) notes.append(node('p','Per artist · '+row.targets[0]+' draft tokens + '+row.targets[1]+' correction tokens targeted. Focus at '+row.plan.center.join(', ')+'.'));
  row.ballots.forEach((b,j)=>{
    notes.append(node('p',(b.lens||'Juror '+(j+1))+' · '+b.rank.join(' › '),'tag'),node('p',b.reason));
    if(b.fix) notes.append(node('p','Suggested repair · '+b.fix),node('p','Local picks · '+Object.entries(b.best).map(([k,i])=>k+' '+i).join(' / '),'cost'));
  });
  critics.append(notes);
}
$('reveal').onclick=()=>{open=!open;draw();};
$('why').oninput=()=>{votes[id()].why=$('why').value;save();};
$('undo').onclick=()=>{delete votes[id()];save();delete orders[id()];switchView();};
$('export').onclick=()=>{
  const file=new Blob([JSON.stringify(Object.values(votes),null,2)],{type:'application/json'});
  const link=node('a'); link.href=URL.createObjectURL(file);link.download='votes.json';link.click();
  setTimeout(()=>URL.revokeObjectURL(link.href),1000);
};
$('close').onclick=()=>document.querySelector('dialog').close();
$('large').onclick=e=>{
  const img=e.currentTarget,x=e.offsetX/img.clientWidth,y=e.offsetY/img.clientHeight;
  img.classList.toggle('zoom');
  $('pan').scrollTo(x*img.clientWidth-$('pan').clientWidth/2,y*img.clientHeight-$('pan').clientHeight/2);
};
switchView();
