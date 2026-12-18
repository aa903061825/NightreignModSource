"""Match a dispatch contract to changed source inputs it actually imports.

Harness replacements are boundaries, not coverage of the game implementation.
This tracks selected inputs; it does not assert runtime branch coverage.
"""
from functools import lru_cache
import hks_allocation as h
import hks_runtime_gates as runtime
import SourceDispatchAudit as dispatch


@lru_cache(maxsize=4)
def literals(source, tables, numeric):
    tokens, declarations, _ = h.parse(source)
    out = {}
    if numeric:
        for item in dispatch.isolated_literals(source, tokens, declarations,
                                               {'includeTopLevelNumericConstants': True}):
            out[item['name']] = runtime.semantic_tokens(item['source'])
    for name in tables:
        try:
            item, = dispatch.isolated_literals(source, tokens, declarations, {'literalTables': [name]})
            out[name] = runtime.semantic_tokens(item['source'])
        except ValueError:
            # Both sides missing is irrelevant to an unrelated edit. A newly
            # missing/nonliteral binding still differs from its valid base.
            out[name] = None
    return out


def bindings(definition, profile, current, previous):
    selected = set(definition.get('functions', ())) | set(definition.get('optionalFunctions', ()))
    stubs = set(definition.get('stubbedExternalHelpers', ())) | set(definition.get('nativeBoundaryMocks', ()))
    harness = (profile.parent/definition['harness']).read_text(encoding='utf-8-sig') if definition.get('harness') else ''
    # Some older harnesses predate the explicit stub inventory. Read actual
    # replacement declarations too; the harness runs after the selected source.
    if harness:
        stubs.update(d['name'] for d in h.parse(harness)[1] if d.get('parentFunctionId') is None)
    real = selected - stubs
    identifiers = {t.value for name in real for body in (current.get(name, ''), previous.get(name, ''))
                   for t in h.hks.lex_hks(body) if t.kind == 'ident'}
    return dict(functions=real, stubbedFunctions=stubs, identifiers=identifiers, harness=harness)


def changed_literals(source, before, definition, bound):
    tables = tuple(name for name in definition.get('literalTables', ()) if name in bound['identifiers'])
    numeric = bool(definition.get('includeTopLevelNumericConstants'))
    if not tables and not numeric:
        return set(), set()
    current, previous = literals(source, tables, numeric), literals(before, tables, numeric)
    names = (current.keys() | previous.keys()) & bound['identifiers']
    changed = {n for n in names if current.get(n) != previous.get(n)}
    replaced = literals(bound['harness'], tables, numeric) if bound['harness'] else {}
    covered = {n for n in names if current.get(n) is not None and replaced.get(n) is None}
    return changed, covered
