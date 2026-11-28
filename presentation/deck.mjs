// Run this callback inside the connected Artifact Session, not as a local deck builder.
const C={ink:'#161616',muted:'#555555',blue:'#0072B2',orange:'#D55E00',green:'#009E73',gray:'#A9A9A9'};
function text(s,name,value,x,y,w,h,size=26,bold=false,color=C.ink){
 const q=s.shapes.add({geometry:'textbox',name,position:{left:x,top:y,width:w,height:h},fill:'none',line:{fill:'none',width:0}});
 q.text=value;q.text.style={typeface:'Arial',fontSize:size,bold,color,insets:0,autoFit:'none',wrap:'square'};return q;
}
function base(p,title,n){
 const s=p.slides.add({width:1280,height:720});s.background.fill='#FFFFFF';
 text(s,'title',title,70,54,1140,67,44,true);
 text(s,'page-number',String(n),1192,672,30,25,18,false,C.muted);return s;
}
const axis={textStyle:{typeface:'Arial',fontSize:19,fill:C.ink},line:{fill:'#666666',width:1}};
const grid={fill:'#DDDDDD',width:1,style:'solid'};
function groupedChart(s,data,before,after,yTitle,max,unit){
 return s.charts.add('bar',{
  position:{left:70,top:178,width:715,height:392},titlePlacement:'none',
  categories:data.graphs,series:[
   {name:before.name,values:before.values,fill:C.gray,line:{fill:'none',width:0}},
   {name:after.name,values:after.values,fill:C.blue,line:{fill:'none',width:0}}],
  barOptions:{direction:'column',grouping:'clustered',gapWidth:90,overlap:0},
  hasLegend:true,legend:{position:'bottom',overlay:false,textStyle:{typeface:'Arial',fontSize:20,fill:C.ink}},
  xAxis:{...axis,majorGridlines:null},
  yAxis:{...axis,min:0,max,majorUnit:unit,numberFormatCode:'0.0',title:{text:yTitle,textStyle:{typeface:'Arial',fontSize:21}},majorGridlines:grid},
  dataLabels:{showValue:true,position:'outEnd',numberFormatCode:max>10?'0.0':'0.00',textStyle:{typeface:'Arial',fontSize:20,fill:C.ink}},
  chartFill:'#FFFFFF',plotAreaFill:'#FFFFFF',chartLine:{fill:'none',width:0},plotAreaLine:{fill:'none',width:0}
 });
}
function notes(n,index,all){
 const start=all.slice(0,index).reduce((a,b)=>a+b.seconds,0),fmt=s=>`${Math.floor(s/60)}:${String(s%60).padStart(2,'0')}`;
 return `Στόχος χρόνου ${fmt(start)}–${fmt(start+n.seconds)} (${n.seconds} δευτερόλεπτα)\n\nΚΕΙΜΕΝΟ ΠΡΟΒΑΣ\n${n.speech}\n\nΓΙΑ ΕΡΩΤΗΣΕΙΣ, ΕΚΤΟΣ ΤΩΝ 4 ΛΕΠΤΩΝ\n${n.remember}\n\nΠΗΓΕΣ\n${n.sources.join('\n')}`;
}
export async function buildSlides({presentation,input}){
 const {data,notes:ns,start,end}=input;
 if(presentation.slides.items.length!==start)throw Error(`Expected ${start} slides before batch; found ${presentation.slides.items.length}`);
 for(let i=start;i<end;i++){
  let s;
  if(i===1){
   s=base(presentation,'Έλξη, άπωση και παραλληλοποίηση',2);
   text(s,'stage-heading','Υπολογιστικά στάδια',70,130,620,28,22,false,C.muted);
   text(s,'backend-heading','Ίδια στάδια σε κάθε έκδοση',790,130,420,28,22,false,C.muted);
   text(s,'probability-title','Πιθανότητες P',70,164,620,42,29,true);
   text(s,'probability','Βάρη των ακμών σε πιθανότητες',70,212,620,50,25);
   text(s,'attraction-title','Έλξη',70,286,620,42,29,true);
   text(s,'attraction','Υπολογισμός μόνο πάνω στις ακμές',70,334,620,50,25);
   text(s,'repulsion-title','Άπωση με Barnes–Hut',70,408,620,42,29,true);
   text(s,'repulsion','Μακρινές ομάδες σημείων προσεγγίζονται\nαπό το κέντρο μάζας τους',70,456,630,80,25);
   text(s,'pthreads-label','Pthreads',790,164,420,42,29,true,C.blue);
   text(s,'pthreads-description','Μόνιμα νήματα και κοινή ουρά',790,212,420,65,24);
   text(s,'openmp-label','OpenMP',790,286,420,42,29,true,C.orange);
   text(s,'openmp-description','Οδηγίες σε παράλληλους βρόχους',790,334,420,65,24);
   text(s,'opencilk-label','OpenCilk',790,408,420,42,29,true,C.green);
   text(s,'opencilk-description','Εργασίες με cilk_for',790,456,420,65,24);
   text(s,'gradient','Κλίση = 4 × (έλξη − άπωση)',70,560,720,42,28,true);
   text(s,'bh-comparison','k49, p=4: Barnes–Hut 12–13× ταχύτερο από την άμεση άπωση',70,615,1120,38,24);
   text(s,'parameters','u=10, θ=0.5, φύλλο m=4. Οι τέσσερις εκδόσεις συμφωνούν αριθμητικά.',70,673,1100,26,18,false,C.muted);
  } else if(i===2){
   s=base(presentation,'Μετρήσεις στα τρία γραφήματα',3);
   text(s,'method','Επιτάχυνση στον Apple M1, πέντε επαναλήψεις',70,127,1130,36,23,false,C.muted);
   for(let g=0;g<data.graphs.length;g++){
    const graph=data.graphs[g];
    s.charts.add('line',{
     position:{left:65+g*388,top:184,width:374,height:357},title:graph,titleTextStyle:{typeface:'Arial',fontSize:27,fill:C.ink},
     categories:data.workers.map(String),lineOptions:{smooth:false},
     series:data.backends.map((b,j)=>({name:data.names[b],values:data.scaling[graph][b],smooth:false,line:{fill:data.colors[b],width:2.6,style:'solid'},marker:{symbol:['circle','square','triangle'][j],size:5,fill:data.colors[b]}})),
     hasLegend:true,legend:{position:'bottom',overlay:false,textStyle:{typeface:'Arial',fontSize:16,fill:C.ink}},
     xAxis:{...axis,title:{text:'Νήματα p',textStyle:{typeface:'Arial',fontSize:19}},majorGridlines:null},
     yAxis:{...axis,min:0,max:6,majorUnit:2,numberFormatCode:'0',majorGridlines:grid},
     chartFill:'#FFFFFF',plotAreaFill:'#FFFFFF',chartLine:{fill:'none',width:0},plotAreaLine:{fill:'none',width:0}
    });
   }
   text(s,'speedup','OpenMP, 8 νήματα: 4.37× στο k49, 4.97× στο Amazon, 5.04× στο coPapers',70,570,1140,42,26,true);
   text(s,'dominant-cost','Η διάσχιση του δέντρου κυριαρχεί στον συνολικό χρόνο.',70,622,1130,36,25);
   text(s,'scope','S = Tσειριακό / Tp. k49 και Amazon σε ρεύμα, coPapers σε μπαταρία.',70,675,1100,26,18,false,C.muted);
  } else if(i===3){
   s=base(presentation,'Η πρόβλεψη για το coPapers',4);
   text(s,'method','Συνολικός χρόνος υπολογισμού, 4 νήματα',70,127,1130,36,23,false,C.muted);
   groupedChart(s,{graphs:data.backends.map(b=>data.names[b])},
    {name:'Πρόβλεψη',values:data.backends.map(b=>data.prediction[b].predicted)},
    {name:'Μέτρηση',values:data.backends.map(b=>data.prediction[b].measured)},'Χρόνος (s)',2.5,.5);
   text(s,'forecast-result','Περίπου ο μισός χρόνος\nαπό την πρόβλεψη',840,200,360,125,31,true);
   text(s,'forecast-errors','Μεγαλύτερη απόκλιση\nστις πιθανότητες P\nκαι στη διάσχιση BH',840,345,360,118,26);
   text(s,'forecast-limit','Κόμβοι και ακμές δεν\nπεριγράφουν όλο το κόστος.',840,500,360,90,25);
   text(s,'prerun-proof','Πρόβλεψη στο GitHub πριν από την εκτέλεση του coPapers, commit 3cf3e2f.',70,624,1130,38,22);
   text(s,'timing-scope','Χρόνοι των υπολογιστικών φάσεων. Μετρήσεις: διάμεσοι πέντε επαναλήψεων.',70,675,1100,26,18,false,C.muted);
  } else if(i===4){
   s=base(presentation,'Η διόρθωση στα Pthreads',5);
   text(s,'method','Κατασκευή δέντρου, 8 νήματα, πέντε ζεύγη μετρήσεων πριν και μετά',70,127,1140,36,23,false,C.muted);
   const ch=groupedChart(s,data,
    {name:'Πριν',values:data.graphs.map(g=>data.tree_fix[g].before_ms)},
    {name:'Μετά',values:data.graphs.map(g=>data.tree_fix[g].after_ms)},'Χρόνος (ms)',110,20);
   ch.yAxis.numberFormatCode='0';
   text(s,'before','Πριν: μία κράτηση ουράς\nγια κάθε κελί',835,205,370,86,26);
   text(s,'after','Μετά: έως 32 κελιά\nανά κράτηση',835,320,370,86,26);
   text(s,'tree-gain','coPapers: 3.23×\nταχύτερη κατασκευή',835,442,375,105,32,true);
   text(s,'scope-caveat','Ίδια αποτελέσματα. Το συνολικό όφελος στο coPapers έχει μεγαλύτερη αβεβαιότητα.',70,600,1130,60,23);
   text(s,'ai-disclosure','Χρήση Codex στην υλοποίηση, στους ελέγχους, στην ανάλυση και στη σύνταξη.',70,672,1100,28,19,false,C.muted);
  }
  s.speakerNotes.text=notes(ns[i],i,ns);
 }
 presentation.slides.getItem(0).speakerNotes.text=notes(ns[0],0,ns);
 return {slideCount:presentation.slides.items.length};
}
