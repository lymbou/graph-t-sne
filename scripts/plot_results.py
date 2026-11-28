#!/usr/bin/env python3
"""Reproducible figures from fixed, completed experiments; never run a solver."""
import argparse
import csv
from datetime import datetime, timezone
import html
import json
import os
from pathlib import Path
import statistics
import sys
from zoneinfo import ZoneInfo

import benchmark as b
import direct_analysis as direct
import forecast_comparison as forecast
import graph_results as graphs
import leaf_analysis as leaves

ROOT = b.ROOT
RUNS = {
    'k49': 'results/benchmarks/k49-20261127-222456-688292',
    'Amazon': 'results/benchmarks/com-Amazon-20261127-222523-349492',
    'coPapers': 'results/benchmarks/coPapersDBLP-20261128-014857-909459',
}
GRAPH_IDS = dict(zip(RUNS, ('k49_norm_10NN', 'com-Amazon', 'coPapersDBLP')))
LEAF_RUN = 'results/leaf-sweep/k49-20261127-211118-956402'
DIRECT_RUN = 'results/direct-comparison/k49-20261127-213459-260554'
PREDICTION = 'results/predictions/coPapersDBLP-20261128-013802-180946'
BACKENDS = b.BACKENDS
NAMES = {'pthreads': 'Pthreads', 'openmp': 'OpenMP', 'opencilk': 'OpenCilk'}
COLORS = dict(zip(BACKENDS, ('#0072B2', '#D55E00', '#009E73')))
PHASE_NAMES = dict(zip(b.KERNEL_PHASES, ('Probabilities P', 'Attraction', 'Tree construction',
                                      'Centers of mass', 'Barnes–Hut walk', 'Normalization', 'Gradient')))
PHASE_COLORS = ('#4477AA', '#EE6677', '#228833', '#CCBB44', '#66CCEE', '#AA3377', '#BBBBBB')
CONFIGS = {(be, mode, p) for be in BACKENDS for mode, ps in
           (('serial', (1,)), ('parallel', (1, 2, 4, 8))) for p in ps}


class Inputs:
    def __init__(self):
        self.hashes = {}

    def read(self, relative):
        path = ROOT / relative
        self.hashes[str(relative)] = b.digest(path)
        return path.read_text(encoding='utf-8')

    def csv(self, relative):
        return list(csv.DictReader(self.read(relative).splitlines()))

    def json(self, relative):
        return json.loads(self.read(relative))


def same_table(calculated, saved):
    if [{k: str(v) for k, v in row.items()} for row in calculated] != saved:
        raise ValueError('Saved summary does not match raw measurements')


def validate_profile(raw, metrics, graph):
    keys = {(r['backend'], r['mode'], int(r['threads'])) for r in raw}
    metric_keys = {(r['backend'], 'serial' if r['version']=='sequential' else 'parallel',
                    int(r['threads'])) for r in metrics}
    if keys != CONFIGS or metric_keys != CONFIGS:
        raise ValueError('Missing or unexpected graph configuration')
    for be, mode, p in sorted(CONFIGS):
        times = [r for r in raw if (r['backend'], r['mode'], int(r['threads'])) == (be, mode, p)]
        version = 'sequential' if mode == 'serial' else be
        ms = [r for r in metrics if (r['backend'], r['version'], int(r['threads'])) == (be, version, p)]
        b.validate_rows(times, mode, be, p, 5, 4, graph)
        graphs.validate_metrics(ms, mode, be, p, 4, 5, graph)
    graphs.check_cases_agree(metrics)
    return b.summarize(raw)


def phase_shares(raw, graph):
    """Shares of mean phase times are additive; do not stack independent medians."""
    result = []
    for be in BACKENDS:
        means = {phase: statistics.mean(float(r['seconds']) for r in raw
                 if r['backend']==be and r['mode']=='parallel' and int(r['threads'])==4
                 and r['phase']==phase) for phase in b.KERNEL_PHASES}
        total = sum(means.values())
        for phase, value in means.items():
            result.append(dict(graph=graph, backend=be, phase=phase,
                               mean_seconds=value, share_percent=100*value/total))
    return result


def load_data():
    inputs = Inputs()
    summaries, metrics_by_graph, shares = {}, {}, []
    reference_sources = None
    for label, folder in RUNS.items():
        meta = inputs.json(folder+'/metadata.json')
        if (meta['status']!='complete' or meta['repetitions']!=5 or meta['theta']!=.5
                or meta['leaf_capacity']!=4 or meta['graph']!='data/'+GRAPH_IDS[label]):
            raise ValueError('Unmatched or incomplete graph run')
        sources = {k:v for k,v in meta['source_sha256'].items() if k.startswith(('src/', 'starter/'))}
        if reference_sources is not None and sources != reference_sources:
            raise ValueError('Numerical source versions differ across graph experiments')
        reference_sources = sources
        raw = inputs.csv(folder+'/raw-timings.csv')
        ms = inputs.csv(folder+'/raw-metrics.csv')
        summaries[label] = validate_profile(raw, ms, GRAPH_IDS[label])
        same_table(summaries[label], inputs.csv(folder+'/summary.csv'))
        same_table(graphs.summarize(ms), inputs.csv(folder+'/phase-profile.csv'))
        metrics_by_graph[label] = graphs.summarize(ms)
        shares.extend(phase_shares(raw, label))
    meta = inputs.json(LEAF_RUN+'/metadata.json')
    if meta['status']!='complete' or meta['repetitions']!=5 or meta['workers']!=4:
        raise ValueError('Incomplete leaf sweep')
    lt, lm = inputs.csv(LEAF_RUN+'/raw-timings.csv'), inputs.csv(LEAF_RUN+'/raw-metrics.csv')
    capacities = (1,2,4,8,16,32,64,128)
    expected = {(be, cap) for be in BACKENDS for cap in capacities}
    if {(r['backend'], int(r['leaf_capacity'])) for r in lt} != expected:
        raise ValueError('Missing leaf configuration')
    if {(r['backend'], int(r['leaf_capacity'])) for r in lm} != expected:
        raise ValueError('Missing leaf metrics')
    for be, cap in sorted(expected):
        rows = [r for r in lt if r['backend']==be and int(r['leaf_capacity'])==cap]
        ms = [r for r in lm if r['backend']==be and int(r['leaf_capacity'])==cap]
        b.validate_rows(rows, 'parallel', be, 4, 5, cap)
        leaves.validate_metrics(ms, be, 4, cap, 5)
    leaves.check_backends_agree(lm, BACKENDS, capacities)
    leaf = leaves.summarize(lt,lm)
    same_table(leaf, inputs.csv(LEAF_RUN+'/summary.csv'))
    if not all(r['reference_pass'] for r in leaf):
        raise ValueError('Leaf accuracy failed')
    meta = inputs.json(DIRECT_RUN+'/metadata.json')
    if meta['status']!='complete' or meta['repetitions']!=5 or meta['workers']!=4:
        raise ValueError('Incomplete direct comparison')
    dr = inputs.csv(DIRECT_RUN+'/raw-timings.csv')
    expected = {(be,n) for be in BACKENDS for n in (32,64,128,256,512,1024,2048,4096,8192,16384,38547)}
    if {(r['backend'],int(r['n'])) for r in dr} != expected:
        raise ValueError('Missing direct comparison configuration')
    for be,n in sorted(expected):
        direct.validate_rows([r for r in dr if r['backend']==be and int(r['n'])==n],be,n,4,5,4)
    ds = direct.summarize(dr)
    same_table(ds, inputs.csv(DIRECT_RUN+'/summary.csv'))
    if not all(r['quality']=='PASS' for r in ds):
        raise ValueError('Direct comparison accuracy failed')
    pred = forecast.load_prediction(ROOT/PREDICTION)
    inputs.csv(PREDICTION+'/predictions.csv')
    inputs.json(PREDICTION+'/metadata.json')
    comparison = forecast.compare(summaries['coPapers'], pred['rows'])
    same_table(comparison, inputs.csv(RUNS['coPapers']+'/prediction-comparison.csv'))
    return dict(inputs=inputs.hashes, summaries=summaries, profiles=metrics_by_graph,
                shares=shares, leaf=leaf, direct=ds, comparison=comparison)


def lookup(data, graph, be, phase='total_phases', mode='parallel', p=4):
    return next(r for r in data['summaries'][graph] if
                (r['backend'],r['phase'],r['mode'],r['threads'])==(be,phase,mode,p))


def plot_all(data, out):
    # Keep plotting caches inside ignored build/, not the user's home directory.
    os.environ.setdefault('MPLCONFIGDIR', str(ROOT/'build/matplotlib-cache'))
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    plt.rcParams.update({'font.family':'DejaVu Sans', 'font.size':10,
                         'axes.spines.top':False, 'axes.spines.right':False,
                         'axes.titleweight':'bold', 'savefig.dpi':180,
                         'pdf.fonttype':42, 'svg.fonttype':'none'})
    artifacts = []

    def save(fig, name, caption, tables):
        fig.savefig(out/(name+'.png'), facecolor='white', bbox_inches='tight', pad_inches=.15)
        fig.savefig(out/(name+'.pdf'), facecolor='white', bbox_inches='tight', pad_inches=.15)
        plt.close(fig)
        artifacts.append(dict(name=name, caption=caption, tables=tables))

    def axis(ax, xlabel, ylabel, log=False):
        ax.set_xlabel(xlabel); ax.set_ylabel(ylabel)
        ax.grid(True, which='major', alpha=.18)
        ax.set_axisbelow(True)
        if log: ax.set_yscale('log')

    def band(ax, x, rows, color, label, prefix='', scale=1000):
        med = [r[prefix+'median_seconds']*scale for r in rows]
        lo = [r[prefix+'min_seconds']*scale for r in rows]
        hi = [r[prefix+'max_seconds']*scale for r in rows]
        ax.plot(x, med, 'o-', color=color, label=label, markersize=4)
        ax.fill_between(x,lo,hi,color=color,alpha=.12)

    for speed in (False,True):
        fig, axs = plt.subplots(1,3,figsize=(12,4.1),layout='constrained')
        for ax, graph in zip(axs,RUNS):
            for be in BACKENDS:
                rows = [lookup(data,graph,be,p=p) for p in (1,2,4,8)]
                if speed:
                    ax.plot((1,2,4,8),[r['speedup_vs_serial'] for r in rows], 'o-',
                            color=COLORS[be], label=NAMES[be], markersize=4)
                else: band(ax,(1,2,4,8),rows,COLORS[be],NAMES[be])
            if speed: ax.plot((1,2,4,8),(1,2,4,8),'--',color='#999999',label='Ideal p×')
            ax.set_title(graph); ax.set_xticks((1,2,4,8))
            axis(ax,'Worker threads', 'Speedup Tserial / Tp' if speed else 'Total phase time (ms)', not speed)
        axs[0].legend(fontsize=8)
        title = 'Speedup against same-executable serial baseline' if speed else 'Total phase time · median of five runs; shading = min–max'
        fig.suptitle(title+'\nLeaf capacity 4 · θ = 0.5',fontsize=12)
        save(fig,'02-speedup' if speed else '01-runtime',
             'Επιτάχυνση ως προς τη σειριακή έκδοση του ίδιου εκτελέσιμου. Η γραμμή p× είναι ιδανικό σημείο αναφοράς, όχι πρόβλεψη. Το p=1 μπορεί να διαφέρει από το σειριακό λόγω διαφορετικής διαδρομής εκτέλεσης.' if speed else
             'Συνολικός χρόνος των επτά σταδίων. Κάθε σημείο είναι η διάμεσος των συνολικών χρόνων πέντε εκτελέσεων. Η σκίαση δείχνει ελάχιστο–μέγιστο, όχι διάστημα εμπιστοσύνης. Ο κατακόρυφος άξονας είναι λογαριθμικός.', ['phase-times.csv'])

    for number,graph in enumerate(RUNS,3):
        fig, axs = plt.subplots(2,4,figsize=(13,6.3),layout='constrained')
        for ax,phase in zip(axs.flat,b.KERNEL_PHASES):
            for be in BACKENDS:
                band(ax,(1,2,4,8),[lookup(data,graph,be,phase,p=p) for p in (1,2,4,8)],COLORS[be],NAMES[be])
                ax.scatter([0],[lookup(data,graph,be,phase,mode='serial',p=1)['median_seconds']*1000],marker='s',s=25,color=COLORS[be])
            ax.set_title(PHASE_NAMES[phase],fontsize=11)
            ax.set_xticks((0,1,2,4,8),('S','1','2','4','8'))
            axis(ax,'S / worker threads','Time (ms)',True)
        axs.flat[-1].axis('off')
        handles,labels=axs.flat[0].get_legend_handles_labels()
        axs.flat[-1].legend(handles,labels,loc='center',frameon=False)
        fig.suptitle(graph+' · phase times · leaf 4, θ = 0.5\nS = serial · median of five runs · shading = min–max · log time axes',fontsize=13)
        save(fig,f'{number:02d}-phases-{graph.lower()}',
             f'{graph}: χρόνος κάθε σταδίου χωριστά. S είναι η σειριακή έκδοση· 1/2/4/8 τα νήματα της παράλληλης. Οι άξονες χρόνου είναι λογαριθμικοί και έχουν διαφορετικά όρια ανά στάδιο: δεν συγκρίνουμε οπτικά το ύψος διαφορετικών πάνελ.', ['phase-times.csv'])

    fig,axs=plt.subplots(1,3,figsize=(12,4.8),layout='constrained')
    for ax,graph in zip(axs,RUNS):
        bottom=[0.0]*3
        for phase,color in zip(b.KERNEL_PHASES,PHASE_COLORS):
            vals=[next(r['share_percent'] for r in data['shares'] if
                       (r['graph'],r['backend'],r['phase'])==(graph,be,phase)) for be in BACKENDS]
            ax.bar(range(3),vals,bottom=bottom,color=color,label=PHASE_NAMES[phase])
            bottom=[a+v for a,v in zip(bottom,vals)]
        ax.set_title(graph);ax.set_xticks(range(3),[NAMES[be] for be in BACKENDS],rotation=20)
        ax.set_ylim(0,100);axis(ax,'','Share of mean total (%)')
    handles,labels=axs[0].get_legend_handles_labels()
    fig.legend(handles,labels,loc='outside lower center',ncol=4,fontsize=9)
    fig.suptitle('Where time goes · 4 workers · mean phase times / mean total',fontsize=13)
    save(fig,'06-phase-shares','Ποσοστό χρόνου ανά στάδιο στα 4 νήματα. Εδώ χρησιμοποιούμε μέσους χρόνους ώστε τα κομμάτια να αθροίζονται ακριβώς στο 100%. Μικρό ποσοστό δεν σημαίνει ότι το στάδιο έχει καλή επιτάχυνση.', ['phase-shares.csv'])

    fig,axs=plt.subplots(1,2,figsize=(11,4.2),layout='constrained')
    for be in BACKENDS:
        rows=sorted((r for r in data['leaf'] if r['backend']==be),key=lambda r:r['leaf_capacity'])
        x=[r['leaf_capacity'] for r in rows]
        band(axs[0],x,rows,COLORS[be],NAMES[be],prefix='repulsion_total_')
    rows=sorted((r for r in data['leaf'] if r['backend']=='openmp'),key=lambda r:r['leaf_capacity'])
    axs[1].plot(x,[r['repulsion_error_max']*100 for r in rows],'o-',label='Repulsion',color='#0072B2')
    axs[1].plot(x,[r['z_error_max']*100 for r in rows],'s-',label='Z',color='#D55E00')
    axs[1].axhline(1,color='#777777',ls='--',label='1% check threshold')
    for ax in axs:
        ax.set_xscale('log',base=2);ax.set_xticks(x,[str(v) for v in x]);ax.legend(fontsize=8)
    axis(axs[0],'Leaf capacity','Complete repulsion stage (ms)')
    axis(axs[1],'Leaf capacity','Error vs supplied reference (%)');axs[1].set_ylim(0,1.1)
    fig.suptitle('k49 · leaf-size tradeoff · 4 workers, θ = 0.5',fontsize=13)
    save(fig,'07-leaf-capacity','Μικρά φύλλα αυξάνουν τα κελιά του δέντρου· μεγάλα φύλλα αυξάνουν τις άμεσες αλληλεπιδράσεις. Η καλύτερη παρατηρημένη διάμεσος είναι σε 4 ή 8 σημεία ανά φύλλο. Κρατήσαμε κοινή χωρητικότητα 4 για δίκαιη σύγκριση. Τα σφάλματα δεξιά είναι της OpenMP· όλοι οι συνδυασμοί περνούν τον έλεγχο.', ['leaf-sweep.csv'])

    fig,axs=plt.subplots(1,3,figsize=(12,4.2),layout='constrained')
    for ax,be in zip(axs,BACKENDS):
        rows=[r for r in data['direct'] if r['backend']==be]; x=[r['n'] for r in rows]
        for method,color,title in [('direct','#D55E00','Direct'),('barnes_hut','#0072B2','Barnes–Hut')]:
            band(ax,x,rows,color,title,prefix=method+'_')
        ax.set_xscale('log',base=2);axis(ax,'Nodes N','Complete repulsion (ms)',True)
        ax.set_title(NAMES[be]);ax.legend(fontsize=8)
    fig.suptitle('k49 subsets · direct versus Barnes–Hut · 4 workers, leaf 4, θ = 0.5',fontsize=12)
    save(fig,'08-direct-vs-bh','Σύγκριση δύο αλγορίθμων για την άπωση, με λογαριθμικούς άξονες. Ο χρόνος Barnes–Hut περιλαμβάνει κατασκευή δέντρου, κέντρα μάζας, διάσχιση και κανονικοποίηση. Και οι δύο χρόνοι περιλαμβάνουν προσωρινές δεσμεύσεις/αποδεσμεύσεις μνήμης. Τα όρια μετάβασης είναι διαστήματα μεταξύ δοκιμασμένων N, όχι ακριβή καθολικά όρια.', ['direct-comparison.csv'])

    fig,axs=plt.subplots(1,3,figsize=(13,5.2),layout='constrained')
    phases=(*b.KERNEL_PHASES,'total_phases')
    for ax,be in zip(axs,BACKENDS):
        rows=[next(r for r in data['comparison'] if
                   (r['backend'],r['mode'],r['threads'],r['phase'])==(be,'parallel',4,phase)) for phase in phases]
        y=list(range(len(phases)))
        predicted=[r['predicted_seconds']*1000 for r in rows]
        measured=[r['measured_median_seconds']*1000 for r in rows]
        for pos,a,z in zip(y,predicted,measured):
            ax.plot([a,z],[pos,pos],color='#BBBBBB',linewidth=2)
        ax.scatter(predicted,y,label='Pre-run prediction',color='#D55E00',marker='s',s=35,zorder=3)
        ax.errorbar(measured,y,xerr=[
            [(r['measured_median_seconds']-r['measured_min_seconds'])*1000 for r in rows],
            [(r['measured_max_seconds']-r['measured_median_seconds'])*1000 for r in rows]],
            fmt='o',label='Measured median (min–max)',color='#0072B2',capsize=3,zorder=3)
        ax.set_yticks(y,[PHASE_NAMES.get(p,'Total phases') for p in phases],fontsize=9)
        ax.invert_yaxis();ax.set_xscale('log');axis(ax,'Time (ms, log scale)','');ax.set_title(NAMES[be])
    handles,labels=axs[0].get_legend_handles_labels()
    fig.legend(handles,labels,loc='outside lower center',ncol=2,fontsize=9)
    fig.suptitle('coPapers · unchanged pre-run forecast vs measured time · 4 workers',fontsize=13)
    save(fig,'09-prediction-vs-measured','Πρόβλεψη πριν από την εκτέλεση και πραγματική διάμεσος, ανά στάδιο και συνολικά. Αρνητική απόκλιση στον συνοδευτικό πίνακα σημαίνει ότι ο κώδικας ήταν ταχύτερος από την πρόβλεψη. Η συνολική πρόβλεψη είναι άθροισμα εκτιμήσεων· ο μετρημένος συνολικός χρόνος είναι διάμεσος αθροισμάτων ανά εκτέλεση.', ['prediction-comparison.csv'])

    fig,axs=plt.subplots(1,2,figsize=(11,4.5),layout='constrained')
    for ax,dimension in zip(axs,('nodes','edges')):
        for be in BACKENDS:
            rows=[lookup(data,g,be) for g in RUNS]
            x=[b.GRAPHS[GRAPH_IDS[g]][0 if dimension=='nodes' else 1] / (1 if dimension=='nodes' else 2) for g in RUNS]
            # No fitted trend: three different graph structures are not a controlled scaling experiment.
            ax.errorbar(x,[r['median_seconds']*1000 for r in rows],
                        yerr=[[1000*(r['median_seconds']-r['min_seconds']) for r in rows],
                              [1000*(r['max_seconds']-r['median_seconds']) for r in rows]],
                        fmt='o',capsize=3,color=COLORS[be],label=NAMES[be])
        for g in RUNS:
            x=b.GRAPHS[GRAPH_IDS[g]][0 if dimension=='nodes' else 1]/(1 if dimension=='nodes' else 2)
            y=max(lookup(data,g,be)['max_seconds'] for be in BACKENDS)*1000
            ax.annotate(g,(x,y),xytext=(0,9),textcoords='offset points',ha='center',fontsize=9)
        ax.set_xscale('log');axis(ax,dimension.title()+' (log scale)','Total phase time (ms)',True)
        ax.margins(x=.20,y=.25);ax.legend(fontsize=8)
    fig.suptitle('Across graph sizes · 4 workers, leaf 4, θ = 0.5\nThree different graphs, not a fitted complexity curve',fontsize=12)
    save(fig,'10-graph-sizes','Συνολικός χρόνος σε σχέση με κόμβους και μη κατευθυνόμενες ακμές (nnz/2). Δεν προσαρμόζουμε καμπύλη πολυπλοκότητας σε τρία διαφορετικά γραφήματα: αλλάζουν επίσης τα βάρη, οι βαθμοί και η γεωμετρία των σημείων.', ['graph-sizes.csv'])
    return artifacts, matplotlib.__version__


def conclusions(data):
    lines=['Ανάλυση μετρήσεων — Graph t-SNE', '',
           'Πηγές: οι τελικές μετρήσεις k49/Amazon/coPapers με leaf=4, θ=0.5 και 5 επαναλήψεις.',
           'Οι χρόνοι εξαιρούν ανάγνωση αρχείων, ελέγχους και αποθήκευση. Δεν εκτελέστηκε νέο πείραμα.', '',
           'Συνολικός χρόνος και επιτάχυνση έναντι της σειριακής έκδοσης:']
    for g in RUNS:
        for be in BACKENDS:
            a,z=lookup(data,g,be,p=4),lookup(data,g,be,p=8)
            lines.append(f"  {g:8} {NAMES[be]:9}: p4 {a['median_seconds']*1000:8.3f} ms ({a['speedup_vs_serial']:.2f}×), p8 {z['median_seconds']*1000:8.3f} ms ({z['speedup_vs_serial']:.2f}×)")
    lines += ['', 'Πού ξοδεύεται ο χρόνος (OpenMP, 4 νήματα, ποσοστά μέσων χρόνων):']
    for g in RUNS:
        rows=sorted((r for r in data['shares'] if r['graph']==g and r['backend']=='openmp'),key=lambda r:-r['share_percent'])
        lines.append('  '+g+': '+', '.join(f"{PHASE_NAMES[r['phase']]} {r['share_percent']:.1f}%" for r in rows[:2]))
    lines += ['', 'Ανά στάδιο — παρατηρήσεις και όρια ερμηνείας:',
              '• P: το k49 έχει βάρη και αναζήτηση βήτα· Amazon/coPapers έχουν ομοιόμορφες γραμμές. Ο αριθμός ακμών μόνος του δεν περιγράφει όλη τη δουλειά.',
              '• Έλξη: η δουλειά είναι ανά ακμή. Άνισα μήκη γραμμών και προσβάσεις στη μνήμη μπορούν να περιορίζουν την επιτάχυνση· οι χρόνοι δεν αποδεικνύουν συγκεκριμένη αιτία.',
              '• Δέντρο/κέντρα μάζας: εξετάζουμε χωριστά τον χρόνο. Η οργάνωση και ο συγχρονισμός μπορούν να κοστίζουν περισσότερο από το κέρδος της παράλληλης εργασίας.',
              '• Διάσχιση Barnes–Hut: κυριαρχεί στα μεγάλα γραφήματα. Η δουλειά εξαρτάται από τη γεωμετρία και τα κελιά που ανοίγουμε, όχι μόνο από n log n.',
              '• Κανονικοποίηση/gradient: πολύ μικροί χρόνοι· διακύμανση και κόστος διαμοιρασμού μπορούν να είναι σημαντικά σε σχέση με την ίδια τη δουλειά.',
              '• Ο M1 έχει 4 πυρήνες απόδοσης και 4 αποδοτικότητας. Τα 8 νήματα δεν ισοδυναμούν με 8 ίδιους πυρήνες, και δεν αναμένουμε αυτόματα διπλασιασμό από τα 4.',
              '• Speedup = Tserial/Tp. Δεν είναι ποσοστό χρήσης CPU. Το Tparallel(1)/Tp δίνεται επίσης στον πίνακα για να ξεχωρίζει η κλιμάκωση της ίδιας παράλληλης έκδοσης.',
              '• Οι ζώνες min–max είναι η παρατηρημένη διακύμανση πέντε επαναλήψεων, όχι στατιστικά διαστήματα εμπιστοσύνης.', '', 'Επιλογή φύλλου:']
    for r in leaves.fastest_accurate(data['leaf']):
        lines.append(f"  {NAMES[r['backend']]}: καλύτερη παρατηρημένη διάμεσος σε leaf={r['leaf_capacity']}, {r['repulsion_total_median_seconds']*1000:.3f} ms, {r['speedup_vs_leaf16']:.2f}× έναντι leaf=16.")
    lines += ['  Κοινή επιλογή leaf=4. Το OpenMP προτίμησε 8 οριακά· δεν ισχυριζόμαστε καθολικό βέλτιστο.', '', 'Άμεση άπωση έναντι Barnes–Hut:']
    for be in BACKENDS:
        rows=[r for r in data['direct'] if r['backend']==be]
        lines.append('  '+NAMES[be]+': '+direct.crossover(rows))
        full=next(r for r in rows if r['n']==38547)
        lines.append(f"    Στο πλήρες k49: {full['direct_over_bh']:.2f}× γρηγορότερο BH (σύγκριση αλγορίθμων, όχι serial/parallel speedup).")
    lines += ['', 'coPapers: πρόβλεψη πριν από την εκτέλεση έναντι μέτρησης (4 νήματα):']
    for r in data['comparison']:
        if (r['mode'],r['threads'],r['phase'])==('parallel',4,'total_phases'):
            lines.append(f"  {NAMES[r['backend']]}: {r['predicted_seconds']:.3f} s → {r['measured_median_seconds']:.3f} s, απόκλιση {r['signed_error_percent']:+.1f}%.")
    lines += ['  Ο μοντελοποιημένος χρόνος ήταν περίπου διπλάσιος. Τα P και tree walk εξηγούν μεγάλο μέρος της υπερεκτίμησης.',
              '  Η πρόβλεψη κατασκευής δέντρου ήταν πολύ κοντύτερα. Δεν αλλάζουμε εκ των υστέρων την αρχική πρόβλεψη.',
              '  Πιθανές επιδράσεις μνήμης/cache δεν έχουν απομονωθεί πειραματικά και δεν παρουσιάζονται ως αποδεδειγμένες αιτίες.', '',
              'Ακρίβεια (μέγιστα σε όλα τα νήματα/εκδόσεις/επαναλήψεις):']
    for g in RUNS:
        profiles=data['profiles'][g]
        rep=max(r['repulsion_error_max'] for r in profiles)*100
        z=max(r['z_error_max'] for r in profiles)*100
        lines.append(f'  {g}: Frep {rep:.6f}%, Z {z:.6f}% — PASS.')
    lines += ['', 'Τα γραφήματα είναι υλικό για επιλογή στην τελική αναφορά, όχι η έτοιμη τετρασέλιδη αναφορά.',
              'Εκκρεμεί το πραγματικό παράδειγμα bug/αργού κώδικα με τεκμηριωμένη διόρθωση. Δεν επινοούμε περιστατικό.']
    return '\n'.join(lines)+'\n'


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path)
    args=parser.parse_args()
    data=load_data()  # Reject incomplete or inconsistent inputs before writing outputs.
    stamp=datetime.now(ZoneInfo('Europe/Athens')).strftime('%Y%m%d-%H%M%S-%f')
    out=args.output_dir or ROOT/'results/analysis'/('figures-'+stamp)
    out=out.resolve();out.mkdir(parents=True,exist_ok=False)
    tables=out/'tables';tables.mkdir()
    b.write_csv(tables/'phase-times.csv',[dict(graph=g,**r) for g,rows in data['summaries'].items() for r in rows])
    b.write_csv(tables/'phase-shares.csv',data['shares'])
    b.write_csv(tables/'leaf-sweep.csv',data['leaf'])
    b.write_csv(tables/'direct-comparison.csv',data['direct'])
    b.write_csv(tables/'prediction-comparison.csv',data['comparison'])
    sizes=[]
    for g in RUNS:
        n,nnz,_=b.GRAPHS[GRAPH_IDS[g]]
        for be in BACKENDS:
            r=lookup(data,g,be)
            sizes.append(dict(graph=g,nodes=n,edges=nnz//2,backend=be,threads=4,
                              median_seconds=r['median_seconds'],min_seconds=r['min_seconds'],max_seconds=r['max_seconds']))
    b.write_csv(tables/'graph-sizes.csv',sizes)
    b.write_csv(tables/'tree-and-quality.csv',[dict(graph=g,**r) for g,rows in data['profiles'].items() for r in rows])
    artifacts,version=plot_all(data,out)
    analysis=conclusions(data)
    (out/'analysis.txt').write_text(analysis,encoding='utf-8')
    sections=[]
    for art in artifacts:
        links=' · '.join(f'<a href="tables/{html.escape(t)}">{html.escape(t)}</a>' for t in art['tables'])
        sections.append(f'<section><a href="{art["name"]}.pdf"><img src="{art["name"]}.png" alt="{html.escape(art["caption"])}"></a><p>{html.escape(art["caption"])}</p><p>Δεδομένα: {links} · <a href="{art["name"]}.pdf">PDF</a></p></section>')
    page='''<!doctype html><html lang="el"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Graph t-SNE — Γραφήματα και ανάλυση</title><style>body{font:17px/1.65 system-ui,sans-serif;max-width:1280px;margin:40px auto;padding:0 24px;color:#203047;background:#f5f7fa}section,article{background:white;padding:24px;margin:24px 0;border:1px solid #dce3eb;border-radius:12px}img{width:100%;height:auto}pre{white-space:pre-wrap;font:inherit}a{color:#006aa4}h1{line-height:1.2}</style><h1>Graph t-SNE: γραφήματα και ανάλυση</h1><p>Αποθηκευμένες μετρήσεις · 5 επαναλήψεις · καμία νέα εκτέλεση αλγορίθμου. Πατήστε σε μια εικόνα για το PDF της.</p>'''
    page+='<article><pre>'+html.escape(analysis)+'</pre></article>'+''.join(sections)+'</html>'
    (out/'index.html').write_text(page,encoding='utf-8')
    b.write_json(out/'manifest.json',dict(status='complete',created_at=datetime.now(timezone.utc).isoformat(),
        input_sha256=data['inputs'],script_sha256=b.digest(Path(__file__)),python=sys.version,
        matplotlib=version,figures=artifacts,notes='No solver executed. Original results and pre-run predictions unchanged.',
        output_sha256={str(p.relative_to(out)):b.digest(p) for p in sorted(out.rglob('*')) if p.is_file()}))
    print(analysis)
    print(f'Plot data checks: PASS\nCreated {len(artifacts)} figures (PNG + PDF), tables, analysis and index.html.\nSaved: {out}')
    print('Open the overview:\nopen "'+str(out/'index.html')+'"')


if __name__=='__main__':
    main()
