// A dimmed projectile variant must retain the entire native effect apart from
// its runtime ID and emission gains. Compare decoded fields, not file layout.
import fs from 'node:fs';
import {isDeepStrictEqual} from 'node:util';
import {FXR} from '@cccode/fxr';

function reducedFields(source, target) {
    const changes = [];
    function visit(a, b, path) {
        if (Object.is(a,b)) return true;
        if (!a || !b || typeof a !== 'object' || typeof b !== 'object') {
            if (!(Number.isFinite(a) && Number.isFinite(b) && a > b && b > 0)) return false;
            if (!/\.appearance\.(rgbMultiplier|diffuseMultiplier|specularMultiplier)(\.(keyframes\.\d+|components\.\d+\.\d+)\.value)?$/.test(path)) return false;
            changes.push({path, before:a, after:b});
            return true;
        }
        if (Array.isArray(a)!==Array.isArray(b) || !isDeepStrictEqual(Object.keys(a),Object.keys(b))) return false;
        return Object.keys(a).every(k=>visit(a[k],b[k],path+'.'+k));
    }
    return visit(source,target,'') && changes.some(x=>x.path.includes('.rgbMultiplier')) ? changes : [];
}

const proofs = {};
for (const [id, target, original, current, copy] of JSON.parse(fs.readFileSync(0,'utf8'))) {
    if (!fs.readFileSync(original).equals(fs.readFileSync(current))) continue;
    const a=(await FXR.read(original)).toJSON(), b=(await FXR.read(copy)).toJSON();
    if (a.id!==id || b.id!==target || id===target) continue;
    b.id=id;
    const changes=reducedFields(a,b);
    if (changes.length) proofs[id]=changes;
}
process.stdout.write(JSON.stringify(proofs));
