# usage: python3 -I master_key_items.py   -> docs/kb/data/ff<N>_key_items_master.tsv (N = 1..6); if a hand-made ff<N>_key_items.tsv exists it is compared
# Rule (validated with in-game tests): a content id is a KEY item when content.type_id = 1 (item) and the
# item row (item.txt, row id = content.type_value) has item.type_id = 2. Names and descriptions come from docs/kb/data/ff<N>_details_master.tsv (message texts).
import csv, io, os, re
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', '..'))
SRC = os.path.join(ROOT, 'docs/kb/source/ff%d/master/')
DATA = os.path.join(ROOT, 'docs/kb/data/')
def tab(n, p): return list(csv.DictReader(io.StringIO(open((SRC % n) + p, encoding='utf-8-sig', newline='').read())))
norm = lambda s: re.sub(r'[^a-z0-9]', '', (s or '').lower().replace('’', "'"))
total = 0
for n in range(1, 7):
    det = {r['id']: r for r in csv.DictReader(open(DATA + 'ff%d_details_master.tsv' % n, encoding='utf-8', newline=''), delimiter='\t')}
    it = {r['id']: r for r in tab(n, 'item.txt')}
    rows = []
    for r in tab(n, 'content.txt'):
        if r['type_id'] != '1' or it.get(r['type_value'], {}).get('type_id') != '2': continue
        d = det.get(r['id'], {})
        rows.append((int(r['id']), d.get('name', ''), d.get('description', ''), it[r['type_value']].get('sort_id', '')))
    rows.sort()
    with open(DATA + 'ff%d_key_items_master.tsv' % n, 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f, delimiter='\t'); w.writerow(['id', 'name', 'description', 'sort_id'])
        for x in rows: w.writerow(x)
    total += len(rows)
    # optional comparison with a hand-typed list (absent in a fresh checkout)
    hand = {}
    hand_path = DATA + 'ff%d_key_items.tsv' % n
    for line in (open(hand_path, encoding='utf-8') if os.path.exists(hand_path) else []):
        if line.startswith('#') or not line.strip() or line.startswith('id\t'): continue
        c = line.rstrip('\n').split('\t')
        if c[0].strip().isdigit(): hand[int(c[0])] = (c[1] if len(c) > 1 else '', c[2] if len(c) > 2 else '')
    nm = sum(1 for i, na, de, _ in rows if i in hand and norm(hand[i][0]) == norm(na))
    ds = [(i, hand[i][1], de) for i, na, de, _ in rows if i in hand and hand[i][1] and norm(hand[i][1]) != norm(de)]
    print('FF%d: %d key items; hand file %d ids: names equal %d, description differs %d' % (n, len(rows), len(hand), nm, len(ds)))
    for i, a, b in ds[:6]: print('   %d hand: %r | master: %r' % (i, a[:70], b[:70]))
print('total', total)
