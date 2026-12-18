// 方案编辑器的遗物候选规则。用于对照掉落算法。
export function candidates(cat, r, row) {
  const g = r.g;
  const order = row ? [0, 1, 2, 3, 4] : [4, 0, 1, 2, 3];
  const rolls = cat.e.some(e => e.pool);   // older plan-wasm.json has no pool flag: fall back to pick
  const other = row ? r.l[row === 1 ? 2 : 1] : null;
  const otherAtk = Boolean(other && cat.l[other[0]]?.budget);
  const otherFeat = Boolean(other && cat.e.find(e => e.l === other[0])?.slot === 0);
  const ok = (e) => {
    if (!(rolls ? e.pool : e.pick)) return false;
    const L = cat.l[e.l];
    if (!L || !((L.grades >> (g - 1)) & 1)) return false;
    if (r.l.some((o, i) => i !== row && o && o[0] === e.l)) return false;
    if (!row) return e.slot === 0;
    if (e.slot === 0) return Boolean((L.slots >> 1) & 1) && !L.budget && (!other || otherAtk);
    if (L.budget) return !otherAtk;
    return !otherFeat;   // 另一条是特色 = 这条得是攻击
  };
  return order.map(gr => ({ head: gr, items: cat.e.filter(e => e.g === gr && ok(e)) })).filter(x => x.items.length);
}

