#!/usr/bin/env python3
"""Decodes the details of every item/weapon/armor of a Pixel Remaster game from its OWN master tables
(docs/kb/source/ff<N>/master/*.txt + message_switch/system_en.txt): the ultimate, exact source.
Usage: python3 -I docs/kb/tools/nsp/master_details.py            (all six games)  -> docs/kb/data/ff<N>_details_master.tsv
Column legend: docs/kb/data/details_master_legend.md"""
import csv, io, os, re, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', '..'))
SRC = os.path.join(ROOT, 'docs/kb/source')
OUT = os.path.join(ROOT, 'docs/kb/data')
COLS = ['id', 'kind', 'name', 'description', 'buy', 'sell', 'atk', 'acc', 'crit', 'def', 'mdef', 'eva', 'meva', 'weight', 'elemental',
        'status', 'resist', 'bonuses', 'special', 'equip', 'two_handed', 'throw']
KIND = {'1': 'item', '2': 'weapon', '3': 'armor'}
# stat labels of the in-game equipment screens (in-game observations: FF IV 'Strength/Agility/Stamina/Intellect/Spirit', FF V 'Agility/Magic', FF VI 'Speed')
LABELS = {1: dict(strength='Strength', agility='Agility', vitality='Stamina', intelligence='Intellect', spirit='Spirit', magic='Magic'),
          2: dict(strength='Strength', agility='Agility', vitality='Stamina', intelligence='Intellect', spirit='Spirit', magic='Magic'),
          3: dict(strength='Strength', agility='Agility', vitality='Stamina', intelligence='Intellect', spirit='Spirit', magic='Magic'),
          4: dict(strength='Strength', agility='Agility', vitality='Stamina', intelligence='Intellect', spirit='Spirit', magic='Magic'),
          5: dict(strength='Strength', agility='Agility', vitality='Stamina', intelligence='Intellect', spirit='Spirit', magic='Magic'),
          6: dict(strength='Strength', agility='Speed', vitality='Stamina', intelligence='Intellect', spirit='Spirit', magic='Magic')}
STATS = ['strength', 'vitality', 'agility', 'intelligence', 'spirit', 'magic']

def load(n):
    base = os.path.join(SRC, 'ff%d' % n)
    def tab(p):
        t = open(os.path.join(base, 'master', p), encoding='utf-8-sig', newline='').read()
        return list(csv.DictReader(io.StringIO(t)))
    msg = {}
    for line in open(os.path.join(base, 'message_switch', 'system_en.txt'), encoding='utf-8-sig').read().splitlines():
        if '\t' in line:
            k, v = line.split('\t', 1); msg[k] = v
    return base, tab, msg

def clean(s):
    s = re.sub(r'<[^>]+>', '', s or '').replace('\\n', ' ')
    s = s.strip()
    if len(s) >= 2 and s[0] == '"' and s[-1] == '"':          # texts that contain commas/quotes are CSV-quoted in the message file
        s = s[1:-1].replace('""', '"').strip('"')
    s = re.sub(r'\(([A-Z]{3,})\)', lambda m: m.group(1).capitalize(), s)   # (RYDIA): the game fills in the character's name
    return re.sub(r'\s+', ' ', s).strip()
def num(v, d=0):
    try: return int(v)
    except Exception: return d

def element(t):
    # the attribute names are bestiary sentences ("Vulnerable to fire.", "Vulnerable to dark energy."): keep the element word
    m = re.fullmatch(r'Vulnerable to (.+?)\.?', t)
    if not m: return t
    w = m.group(1).replace(' energy', '').replace('projectiles', 'projectile')
    return w[:1].upper() + w[1:]

def decode(n):
    base, tab, msg = load(n)
    text = lambda k: clean(msg.get(k, '')) if k and k != 'None' else ''
    weapons = {r['id']: r for r in tab('weapon.txt')}
    armors = {r['id']: r for r in tab('armor.txt')}
    items = {r['id']: r for r in tab('item.txt')}
    jobs = {r['id']: text(r['mes_id_name']) for r in tab('job.txt')}
    jobgroups = {}
    for r in tab('job_group.txt'):
        acc = [int(k[3:-7]) for k, v in r.items() if k.startswith('job') and k.endswith('_accept') and v == '1']
        jobgroups[r['id']] = acc
    attr_name = {}
    attr_groups = {}
    for r in tab('attribute_group.txt'):
        nm = element(text(r['mes_id_name']))
        if nm: attr_name.setdefault(r['attribute_id'], nm)
        attr_groups.setdefault(r['group_id'], []).append(r['attribute_id'])
    if n in (1, 2):    # FF I / II have no bestiary weakness texts: ids 1-3 are Fire, Ice, Lightning in every other game
        for k, v in (('1', 'Fire'), ('2', 'Ice'), ('3', 'Lightning')): attr_name.setdefault(k, v)
    cond = {r['id']: text(r['mes_id_name']) for r in tab('condition.txt')}
    cgroups = {}
    for r in tab('condition_group.txt'):
        cgroups.setdefault(r['group_id'], []).append(r['condition_id'])
    sold = {r['content_id'] for r in tab('product.txt')}   # the items a shop really sells (others have a base price only)
    out = []
    njobs = len(jobs)
    for c in tab('content.txt'):
        if c['type_id'] not in KIND: continue
        kind = KIND[c['type_id']]
        row = {'items': items, 'weapon': weapons, 'armor': armors}.get({'item': 'items'}.get(kind, kind), {}).get(c['type_value'], {})
        d = dict.fromkeys(COLS, '')
        d['id'] = c['id']; d['kind'] = kind; d['name'] = text(c['mes_id_name']); d['description'] = text(c['mes_id_description'])
        buy, sell = num(row.get('buy'), 0), num(row.get('sell'), 0)
        d['buy'] = str(buy) if buy > 0 and c['id'] in sold else ''
        d['sell'] = str(sell) if sell > 0 and row.get('sales_not_possible', '0') != '1' else ''
        if kind == 'weapon':
            d['atk'] = row.get('attack', ''); d['acc'] = row.get('accuracy_rate', ''); d['crit'] = row.get('critical_rate', '')
            d['eva'] = row.get('evasion_rate', '')
            d['weight'] = row.get('weight', '')
            d['two_handed'] = 'yes' if row.get('two_handed_flag') == '1' else ''
            d['throw'] = 'yes' if row.get('throw_flag') == '1' else ''
        if kind == 'armor':
            d['def'] = row.get('defense', ''); d['mdef'] = row.get('ability_defense', ''); d['eva'] = row.get('evasion_rate', '')
            d['meva'] = row.get('ability_evasion_rate', ''); d['weight'] = row.get('weight', '')
        if kind in ('weapon', 'armor'):
            lab = LABELS[n]
            bon = []
            for s in STATS:
                v = num(row.get(s))
                if v: bon.append('%s %+d' % (lab[s], v))
            for k, nm in (('max_hp_up', 'Max HP'), ('max_mp_up', 'Max MP')):
                v = num(row.get(k))
                if v: bon.append('%s %+d' % (nm, v))
            d['bonuses'] = ', '.join(bon)
            el = []
            if kind == 'weapon':
                if row.get('attribute_id', '0') not in ('0', ''): el.append(attr_name.get(row['attribute_id'], ''))
                g = row.get('attribute_group_id', '0')
                if g not in ('0', ''):
                    for a in attr_groups.get(g, []): el.append(attr_name.get(a, ''))
                st = []
                g = row.get('additional_condition_group_id', '0')
                if g not in ('0', ''):
                    for cid in cgroups.get(g, []): st.append(cond.get(cid, ''))
                d['status'] = ', '.join(dict.fromkeys(x for x in st if x))
            else:
                rs = []
                g = row.get('resistance_attribute', '0')
                if g not in ('0', ''):
                    for a in attr_groups.get(g, []): rs.append(attr_name.get(a, ''))
                g = row.get('resistance_condition', '0')
                if g not in ('0', ''):
                    for cid in cgroups.get(g, []): rs.append(cond.get(cid, ''))
                d['resist'] = ', '.join(dict.fromkeys(x for x in rs if x))
            d['elemental'] = ', '.join(dict.fromkeys(x for x in el if x))
            jg = row.get('equip_job_group_id', '0')
            acc = jobgroups.get(jg, [])
            if acc:
                names = list(dict.fromkeys(jobs.get(str(j), 'job%d' % j) for j in acc))
                d['equip'] = 'All' if len(acc) >= njobs else ', '.join(names)
        out.append(d)
    return out

def main():
    for n in range(1, 7):
        rows = decode(n)
        with open(os.path.join(OUT, 'ff%d_details_master.tsv' % n), 'w', encoding='utf-8', newline='') as f:
            w = csv.writer(f, delimiter='\t', lineterminator='\n'); w.writerow(COLS)
            for d in rows: w.writerow([d[c] for c in COLS])
        print('FF%d: %d rows' % (n, len(rows)), file=sys.stderr)

if __name__ == '__main__': main()
