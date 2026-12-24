import json,sys,csv,statistics,itertools,hashlib
from pathlib import Path
p=Path(__file__).resolve().parent
med=statistics.median
names={'cpp':'C++','rust':'Rust','csharp':'C#'}
layouts={'flat':'РК обычный','packed':'РК уплотнённый','compact':'АК компактный','dense':'АК плотный'}
dataset={}
for n,f,c in [(10000,'comparison.json','confirm.json'),(100000,'100k.json','recheck100.json'),(1000000,'1m.json',None)]:
    a=json.loads((p/f).read_text())
    assert not a['errors'] and a['expected']['secrets']==n
    raw=a['results']
    for r in raw:
        assert all(z['hits']==110 and z['checksum']==7247678803529458 and z['candidates']==(114 if r['layout'] in ('flat','packed') else 0) for z in r['samples']+r['warmups'])
    for lang,layout in itertools.product(names,layouts):
        g=[r for r in raw if r['language']==lang and r['layout']==layout]
        v=[r['median_mib_s'] for r in g if not r.get('block') and 'paired' not in r['modes']]
        paired=[r['median_mib_s'] for r in g if 'paired' in r['modes']]
        assert len(v)==6 and len(paired)==4
        if c:
            checks=[x for r in json.loads((p/c).read_text()) if (r['language'],r['layout'])==(lang,layout) for x in r['mib_s']]
        else:checks=[128/s['seconds'] for r in g if r.get('block') for s in r['samples']]
        assert len(checks)==25
        dataset[n,lang,layout]=[n,names[lang],layouts[layout],*v,med(checks),g[0]['index_bytes']/2**20,med(r['peak_working_set'] for r in g)/2**20,med(r['build_seconds'] for r in g)*1000,v[5]/v[0],100*(v[5]/v[4]-1),*paired]
head=['Секреты','Язык','Индекс','1','2','4','8','16','32','32 повтор','Индекс, МиБ','Пик, МиБ','Сборка, мс','×32','SMT, %','2 парно','4 парно','8 парно','16 парно']
with (p/'scale.csv').open('w',encoding='utf-8-sig',newline='') as f:
    w=csv.writer(f,delimiter=';')
    w.writerow(head)
    for r in dataset.values():w.writerow(r[:3]+[f'{v:.3f}'.replace('.',',') for v in r[3:]])
h="""<!doctype html><html lang=ru><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>Поиск синтетических секретов</title>
<style>body{font:16px/1.52 system-ui;color:#182e40;margin:32px auto;padding:0 16px;max-width:1200px}table{font-size:14px;border-collapse:collapse;white-space:nowrap;width:100%;font-variant-numeric:tabular-nums}th,td{text-align:right;padding:8px;border-bottom:1px solid #dfe8ed}th{background:#183850;color:white;cursor:pointer}td:nth-child(-n+2),th:nth-child(-n+2){text-align:left}section{overflow:auto;margin-bottom:30px}b{color:#006756}p{max-width:940px}h1{line-height:1.2}select{font:inherit;padding:4px}small{color:#087465;font-weight:700}h2{margin:32px 0 10px}</style>
<small>RYZEN 9 9950X · HYPER-V · WINDOWS 11 PRO</small><h1>Как размер словаря влияет на скорость поиска</h1>
<p>Корпус 128 МиБ, 110 совпадений. РК — Рабин — Карп с HMAC-SHA256. АК — Ахо — Корасик. В каждой ячейке первой таблицы показан лучший результат среди трёх языков и двух индексов алгоритма. Отношение выше единицы означает преимущество РК.</p>"""
def fmt(x):
    return f'{x:.2f}'.replace('.',',') if isinstance(x,float) else str(x)
def table(headers,rows,highlight=False):
    global h
    h+='<section><table><thead><tr>'+''.join(f'<th>{k}</th>' for k in headers)+'</tr></thead><tbody>'
    for row in rows:
        h+='<tr>'
        for j,v in enumerate(row):
            label=fmt(v);style=''
            if highlight and isinstance(v,float):
                best=max(r[j] for r in rows)
                if v==(min(r[j] for r in rows) if headers[j] in head[10:13] else best):label='<b>'+label+'</b>'
                style=f'background:linear-gradient(90deg,#dff3ef {100*v/best:.2f}%,transparent 0)'
            h+=f'<td style="{style}" data-v="{v}">{label}</td>'
        h+='</tr>'
    h+='</tbody></table></section>'
rows=[]
for n in [10000,100000,1000000]:
    for j in range(3,10):
        a,b=[max((r for (count,lang,layout),r in dataset.items() if n==count and layout in group),key=lambda r:r[j]) for group in [('flat','packed'),('compact','dense')]]
        rows.append([n,head[j],a[1]+' '+a[2],a[j],b[1]+' '+b[2],b[j],a[j]/b[j]])
        print(n,head[j],a[1],a[2],round(a[j],1),b[1],b[2],round(b[j],1),round(a[j]/b[j],3))
table(['Секреты','Workers','Лучший РК','МиБ/с','Лучший АК','МиБ/с','РК / АК'],rows)
h+='<p>Нажмите на заголовок столбца для сортировки. До 16 workers используется один логический процессор на видимое ядро. В парных сериях заняты оба потока каждого выбранного ядра. Гипервизор определяет размещение на хосте.</p>'
for n in [1000000,100000,10000]:
    data=[r for (count,l,t),r in dataset.items() if count==n]
    h+='<h2>'+f'{n:,}'.replace(',',' ')+' секретов · скорость, МиБ/с</h2>'
    table(head[1:10]+head[13:15],[r[1:10]+r[13:15] for r in data],True)
    h+='<h3>Память, построение и парное размещение SMT</h3>'
    table(head[1:3]+head[10:13]+head[15:],[r[1:3]+r[10:13]+r[15:] for r in data],True)
h+="""<h2>Условия измерения</h2><p>Два прогрева, семь измерений, медиана. «32 повтор» — медиана 25 отдельных проходов. Для 10 и 100 тысяч порядок движков перемешан по блокам. На миллионе блоки выполнялись подряд с повторным использованием индекса. Измеряется сканирование массива, включая запуск и завершение потоков. Подготовка, ввод и сборка исключены.</p>
<p>Размер индекса рассчитан по заполненным элементам. Пик — рабочий набор процесса Windows с корпусом, рантаймом и буферами. Это резидентная память, она может быть меньше размера индекса при подкачке. Сборка начинается после чтения подготовленных записей, без расчёта HMAC в Python. Для 10 и 100 тысяч показаны медианы по процессам. Для миллиона используется одна сборка на вариант.</p>
<p>При 10 тысячах формат слота РК — 16 бит метки и 16 бит номера. При 100 тысячах и миллионе — 12 и 20 бит. Размеры таблицы — 32 768, 262 144 и 2 097 152 слота. Полное сравнение rolling hash и HMAC сохранено. Все секреты синтетические, алфавит base64url.</p>
<script>document.querySelectorAll('th').forEach(t=>t.onclick=()=>{let b=t.closest('table').tBodies[0],i=t.cellIndex;t.asc=!t.asc;let v=r=>r.cells[i].dataset.v;b.append(...Array.from(b.rows).sort((a,c)=>v(a).localeCompare(v(c),'ru',{numeric:true})*(t.asc?1:-1)))})</script></html>"""
(p/'scale.html').write_text(h,encoding='utf8')
intro=h.index('<p>Корпус')
base=h[intro:]
h=h[:intro]+"""<p>128 МиБ, 110 совпадений. РК — Рабин — Карп с HMAC-SHA256, АК — Ахо — Корасик. Все результаты в МиБ/с, если не указано иное. При увеличении числа слотов сокращается число проб при поиске, но растёт размер горячей таблицы. Единого порога по числу секретов в этих тестах нет.</p>
<h2>Контроль после подбора ёмкости · 32 потока</h2><p>Для каждого размера взяли число слотов с лучшей контрольной медианой C++ и затем независимо запустили все три языка. Пять блоков со случайным порядком вариантов, по 2 прогрева и 5 измерений. Медиана 25 проходов. На миллионе из этого повтора исключён плотный АК, его отдельный результат есть ниже.</p>"""
extra=[]
for n,slots in [(10000,131072),(100000,524288),(1000000,4194304)]:
    data=json.loads((p/f'shuffle{n}.json').read_text())
    for lang in names:
        def collect(layout):
            values=[x for r in data if (r['language'],r['layout'])==(lang,layout) for x in r['mib_s']]
            if not values:return '—'
            assert len(values)==25
            return med(values)
        rk,compact,dense=map(collect,['packed','compact','dense'])
        best=max(compact,dense if isinstance(dense,float) else 0)
        extra.append([n,names[lang],slots,rk,compact,dense,100*(rk/best-1)])
        print('FINAL',n,lang,round(rk,1),round(compact,1),round(dense,1) if isinstance(dense,float) else '-',round(100*(rk/best-1),1))
table(['Секреты','Язык','Слоты','РК уплотн.','АК комп.','АК плотн.','РК к лучшему АК, %'],extra)
h+='<h2>Подбор ёмкости · C++</h2><p>При одинаковом числе секретов меняется только число слотов уплотнённого индекса. Колонка «32 повтор» — медиана 25 контрольных измерений. Первая строка каждого размера взята из исходной серии. Объём индекса не включает резерв массива.</p>'
caprows=[]
for n in [10000,100000,1000000]:
    r=dataset[n,'cpp','packed']
    cap=1<<(2*n-1).bit_length()
    caprows.append([n,cap,100*n/cap,r[10],*r[3:10]])
    for slots in [2*cap,4*cap]:
        data=json.loads((p/f'tune-{n}-{slots}.json').read_text())
        assert not data['errors'] and data['slots']==slots
        g=data['results']
        speeds=[r['median_mib_s'] for r in g if not r['block']]
        checks=[128/s['seconds'] for r in g if r['block'] for s in r['samples']]
        assert len(checks)==25 and len(speeds)==6
        caprows.append([n,slots,100*n/slots,g[0]['index_bytes']/2**20,*speeds,med(checks)])
table(['Секреты','Слоты','Занято, %','МиБ',*head[3:10]],caprows)
h+='<h2>По обе стороны удвоения · C++</h2><p>При стандартном выборе размера таблицы ёмкость равна ближайшей сверху степени двойки для 2N. Два прогрева и пять измерений после увеличения, семь до. Прочерк означает, что замер не выполнялся.</p>'
probes=[]
for n in [32769,65536,65537,131072,131073,262145,524289]:
    data=json.loads((p/f'probe{n}.json').read_text())
    assert not data['errors']
    rates={(r['layout'],r['workers']):r['median_mib_s'] for r in data['results']}
    slots=1<<(2*n-1).bit_length()
    probes.append([n,slots,100*n/slots,*[rates.get((l,w),'—') for w in [1,32] for l in ['packed','compact']]])
table(['Секреты','Слоты','Занято, %','РК 1','АК 1','РК 32','АК 32'],probes)
h+='<h2>Исходная серия до подбора ёмкости</h2><p>10 и 100 тысяч измерены при 8 ГиБ ОЗУ, миллион и новые проверки ёмкости — при 16 ГиБ. Все сравнения в первом разделе выполнены при 16 ГиБ.</p>'+base
with (p/'tuning.csv').open('w',encoding='utf-8-sig',newline='') as f:
    w=csv.writer(f,delimiter=';')
    for labels,body in [(['Секреты','Язык','Слоты','РК уплотн.','АК комп.','АК плотн.','РК к лучшему АК, %'],extra),(['Секреты','Слоты','Занято, %','МиБ',*head[3:10]],caprows),(['Секреты','Слоты','Занято, %','РК 1','АК 1','РК 32','АК 32'],probes)]:
        w.writerow(labels)
        for row in body:w.writerow([fmt(x) for x in row])
        w.writerow([])
(p/'scale.html').write_text(h,encoding='utf8')
