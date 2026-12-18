"""Read-only, bounded numeric call-site inspection of UTF-8 HKS source.
Uses the maintained structural lexer and function boundaries. It never executes
HKS, rewrites an input, or treats a diagnostic view as a runtime implementation.
"""
from __future__ import annotations
import argparse, ast, hashlib, json, math, operator
from pathlib import Path
from typing import Any
import HksSemanticAdapter as hks

OPS = {ast.Add: operator.add, ast.Sub: operator.sub, ast.Mult: operator.mul,
       ast.Div: operator.truediv, ast.Mod: operator.mod, ast.Pow: operator.pow}

def evaluate(node: ast.AST, depth: int = 0) -> int | float:
    if depth > 40:
        raise ValueError('numeric expression exceeds depth bound')
    if isinstance(node, ast.Constant) and type(node.value) in (int, float):
        value = node.value
    elif isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.UAdd, ast.USub)):
        operand = evaluate(node.operand, depth + 1)
        value = -operand if isinstance(node.op, ast.USub) else operand
    elif isinstance(node, ast.BinOp) and type(node.op) in OPS:
        left, right = evaluate(node.left, depth + 1), evaluate(node.right, depth + 1)
        if isinstance(node.op, ast.Pow) and (abs(left) > 1e6 or abs(right) > 8):
            raise ValueError('power exceeds bounded numeric inspection')
        value = OPS[type(node.op)](left, right)
    else:
        raise ValueError('not a closed numeric expression')
    if not math.isfinite(value) or abs(value) > 1e12:
        raise ValueError('numeric result exceeds bound')
    return value

def numeric(tokens: list[Any]) -> int | float | None:
    if not tokens or len(tokens) > 180:
        return None
    if any(t.kind != 'number' and t.value not in ('+', '-', '*', '/', '%', '^', '(', ')') for t in tokens):
        return None
    try:
        expression = ' '.join(t.value for t in tokens).replace('^', '**')
        return evaluate(ast.parse(expression, mode='eval').body)
    except (SyntaxError, ValueError, ZeroDivisionError, OverflowError, TypeError):
        return None

def inspect(source: Path, output: Path, wanted: set[int], names: set[str]) -> dict[str, Any]:
    raw = source.read_bytes()
    if raw.startswith(b'\x1bLua'):
        raise ValueError('UTF-8 source is required; bytecode is not implicitly decompiled')
    text = raw.decode('utf-8-sig')
    tokens = hks.lex_hks(text)
    declarations, _ = hks.parse_function_declarations(tokens, hks.validate_source_blocks(tokens))
    findings = []
    output.mkdir(parents=True, exist_ok=True)
    for declaration in declarations:
        local = tokens[declaration['startIndex']:declaration['endIndex'] + 1]
        calls = []; edits = []
        for index, token in enumerate(local):
            if token.kind != 'ident' or index + 1 >= len(local) or local[index + 1].value != '(':
                continue
            end = hks.matching_index(local, index + 1, '(', ')')
            arguments = hks._split_source_expression(local[index + 2:end])
            values = [numeric(argument) for argument in arguments]
            matches = [value for value in values if value is not None and value in wanted]
            if matches:
                calls.append({'callee': token.value, 'numericArguments': values,
                              'matchedValues': matches, 'offset': token.start,
                              'source': text[token.start:local[end].end]})
            for argument, value in zip(arguments, values):
                if value is not None and len(argument) > 1:
                    value = int(value) if float(value).is_integer() else value
                    edits.append((argument[0].start, argument[-1].end, str(value)))
        if not calls and declaration['name'] not in names:
            continue
        nonoverlap = []
        for start, end, value in sorted(set(edits), key=lambda item: (item[0], -item[1])):
            if not nonoverlap or start >= nonoverlap[-1][1]:
                nonoverlap.append((start, end, value))
        diagnostic = text[declaration['start']:declaration['end']]
        for start, end, value in reversed(nonoverlap):
            a, b = start - declaration['start'], end - declaration['start']
            diagnostic = diagnostic[:a] + value + diagnostic[b:]
        safe_name = ''.join(c if c.isalnum() or c in '_-' else '_' for c in declaration['name'])
        file = output / (safe_name + '-' + str(declaration['start']) + '.txt')
        if file.resolve() == source.resolve():
            raise ValueError('output overlaps source')
        file.write_text(diagnostic, encoding='utf-8')
        findings.append({'function': declaration['name'], 'start': declaration['start'],
                         'bodyTokenHash': declaration['bodyTokenHash'], 'calls': calls,
                         'diagnosticView': str(file), 'sourceLength': declaration['end'] - declaration['start']})
    after = hashlib.sha256(source.read_bytes()).hexdigest()
    before = hashlib.sha256(raw).hexdigest()
    if after != before:
        raise ValueError('source changed during inspection')
    return {'schema': 'EldenNR.HksSourceNumericCalls.v1', 'status': 'PASS',
            'scope': 'READ_ONLY_INSPECTION_NOT_RUNTIME_PROOF', 'source': str(source),
            'sourceSha256': before, 'sourceUnchanged': True, 'wantedIds': sorted(wanted),
            'wantedFunctions': sorted(names), 'functions': findings}

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--report', required=True, type=Path)
    parser.add_argument('--ids', default='')
    parser.add_argument('--functions', default='')
    args = parser.parse_args()
    if args.report.resolve() == args.source.resolve():
        raise ValueError('report overlaps source')
    result = inspect(args.source, args.output, {int(i) for i in args.ids.split(',') if i},
                     {i for i in args.functions.split(',') if i})
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'status': result['status'], 'functions': len(result['functions']),
                      'matchedCalls': sum(len(f['calls']) for f in result['functions']),
                      'sourceUnchanged': result['sourceUnchanged']}))
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
