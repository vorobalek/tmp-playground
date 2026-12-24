from pathlib import Path
import json, statistics, itertools, csv
med=statistics.median
p=Path(__file__).resolve().parent
a=json.loads((p/'comparison.json').read_text())
confirm=json.loads((p/'confirm.json').read_text())
prep=json.loads((p/'preparation.json').read_text())
assert len(a['results'])==120 and not a['errors'] and len(confirm)==60
langs={'cpp':'C++','rust':'Rust','csharp':'C#'}
layouts={'flat':'РК обычный','packed':'РК уплотнённый','compact':'АК компактный','dense':'АК плотный'}
rows=[]
for lang,layout in itertools.product(langs,layouts):
    group=[r for r in a['results'] if r['language']==lang and r['layout']==layout]
    assert len(group)==10 and len(set(r['index_bytes'] for r in group))==1
    for r in group:
        assert len(r['samples'])==7 and len(r['warmups'])==2 and r['peak_working_set']>128*2**20
        for sample in r['samples']+r['warmups']:
            assert sample['hits']==110 and sample['checksum']==7247678803529458 and sample['candidates']==(114 if layout in ('flat','packed') else 0)
    v=[r['median_mib_s'] for r in group if 'paired' not in r['modes']]
    w=[r['median_mib_s'] for r in group if 'paired' in r['modes']]
    blocks=[r['mib_s'] for r in confirm if r['language']==lang and r['layout']==layout]
    assert len(blocks)==5
    c=med(sum(blocks,[]))
    native=1000*med(r['build_seconds'] for r in group)
    pre=1000*med(prep['rk' if layout in ('flat','packed') else 'ac'])
    row=[langs[lang],layouts[layout],*v,c,v[4]/v[0],v[5]/v[0],100*(v[5]/v[4]-1),group[0]['index_bytes']/2**20,med(r['peak_working_set'] for r in group)/2**20,native,pre,*w]
    rows.append(row)
    print(lang,layout,*[round(x,2) for x in row[2:16]])
headers=['Язык','Индекс','1','2','4','8','16','32','32 повтор','×16','×32','SMT %','Индекс МиБ','Пик МиБ','Сборка мс','Подгот. мс','2 SMT','4 SMT','8 SMT','16 SMT']
with (p/'table.csv').open('w',encoding='utf-8-sig',newline='') as f:
    wr=csv.writer(f,delimiter=';')
    wr.writerow(headers)
    for r in rows:wr.writerow(r[:2]+[f'{x:.3f}'.replace('.',',') for x in r[2:]])
h="""<!doctype html><html lang=ru><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>Сканирование · Ryzen 9 9950X</title>
<style>body{max-width:1160px;margin:36px auto;padding:0 18px 48px;color:#182e40;font:16px/1.55 system-ui}h1,h2{line-height:1.2}h2{margin-top:42px}small{color:#126b60;font-weight:700}p{max-width:900px}div{overflow:auto}table{border-collapse:collapse;width:100%;white-space:nowrap;font-variant-numeric:tabular-nums;font-size:14px}td,th{padding:8px;text-align:right;border-bottom:1px solid #dae4e9}td:nth-child(-n+2),th:nth-child(-n+2){text-align:left}tr:nth-child(4n+1){border-top:2px solid #839aaa}th{background:#16394b;color:white;cursor:pointer}b{color:#006958}button{font:inherit} @media print{table{font-size:10px}td,th{padding:4px}h2{break-after:avoid}div{break-inside:avoid}}</style>
<small>WINDOWS 11 PRO · HYPER-V · AMD RYZEN 9 9950X</small>
<h1>Поиск 10 000 синтетических секретов</h1>
<p>128 МиБ одинаковых данных, длина секретов 24, 32 и 40 байт. РК — Рабин — Карп с HMAC-SHA256. АК — Ахо — Корасик. Нажмите на заголовок столбца для сортировки.</p>"""
def table(cols):
    global h
    h+='<div><table><thead><tr>'+''.join('<th>'+headers[i]+'</th>' for i in cols)+'</tr></thead><tbody>'
    for r in rows:
        h+='<tr>'
        for i in cols:
            if i<2:h+='<td>'+r[i]+'</td>';continue
            val=r[i];best=(min if 12<=i<=15 else max)(line[i] for line in rows)
            label=f'{val:.2f}'.replace('.',',')
            if val==best:label='<b>'+label+'</b>'
            h+=f'<td data-v="{val}" style="background:linear-gradient(90deg,#e1f4ef {100*val/max(line[i] for line in rows):.2f}%,transparent 0)">{label}</td>'
        h+='</tr>'
    h+='</tbody></table></div>'
h+='<h2>Скорость сканирования, МиБ/с</h2><p>До 16 workers выбрано по одному логическому процессору на ядро. На 32 доступны оба потока. Медиана семи проходов после двух прогревов. Повтор — медиана 25 проходов в пяти блоках со случайным порядком движков. Включены запуск и соединение потоков.</p>'
table(range(9))
h+='<h2>Память и время построения</h2><p>Медианы по десяти процессам на вариант. Индекс включает заполненные элементы без резервной ёмкости и заголовков объектов. Пик — максимальный рабочий набор процесса по данным Windows, включая корпус, среду выполнения и временную память. Сборка начинается после чтения записей и может включать JIT. Подготовка — отдельный замер сериализации в Python из готовых секретов, включая расчёт хешей и HMAC для РК.</p>'
table([0,1,12,13,14,15])
h+='<h2>Масштабирование и размещение SMT</h2><p>×16 и ×32 — ускорение относительно одного worker. SMT % — прирост с 16 до 32. Последние четыре столбца — МиБ/с при размещении двух workers на каждое выбранное гостевое ядро. Hyper-V управляет размещением на хосте.</p>'
table([0,1,9,10,11,16,17,18,19])
h+="""<h2>Проверка результатов</h2><p>120 конфигураций, 1080 проходов с учётом прогрева. Каждый дал 110 совпадений и контрольную сумму 7247678803529458. РК выполнил 114 проверок HMAC за проход. АК использует точные переходы без HMAC. Отдельные тесты проверяют 31 границу и пересекающиеся совпадения. Скорость относится к сканированию в памяти. Чтение Git и распаковка объектов не измерялись.</p>
<script>document.querySelectorAll('th').forEach(th=>th.onclick=()=>{let body=th.closest('table').tBodies[0],i=th.cellIndex;th.asc=!th.asc;let val=r=>r.cells[i].dataset.v??r.cells[i].textContent;body.append(...Array.from(body.rows).sort((a,b)=>(i<2?val(a).localeCompare(val(b)):Number(val(a))-Number(val(b)))*(th.asc?-1:1)))})</script></html>"""
(p/'report.html').write_text(h,encoding='utf8')
