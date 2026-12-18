"""Build explicit target recipes for reviewed parallel literal HKS insertions.

The default strict three-way merger is unchanged. A caller must supply exact
source/target fragments and the identical accepted insertion. No replacement,
deleted target token, fuzzy anchor, silent ordering choice, or unreviewed merge
is permitted. The resulting function is still applied by the normal Owner
adapter under exact before/after identities.
"""
from __future__ import annotations
import hashlib
from pathlib import Path
from text_audio_batch import load_module,merge_function_delta


def require(condition,message):
    if not condition:raise ValueError('REVIEWED_HKS_INSERTION_'+message)


def digest(text):
    return hashlib.sha256(text.encode('utf-8')).hexdigest()


def only_function(parser,name,text):
    tokens=parser.lex_hks(text)
    ends=parser.validate_source_blocks(tokens)
    declarations,_=parser.parse_function_declarations(tokens,ends)
    roots=[entry for entry in declarations if entry.get('parentFunctionId') is None]
    # merge_function_delta additionally checks the signature in its own parser.
    require(bool(declarations),'NO_FUNCTION')
    return tokens


def reviewed_union(project: Path,name: str,before: str,after: str,current: str,resolutions: list[dict]):
    require(bool(resolutions),'EMPTY_POLICY')
    parser=load_module('eldennr_reviewed_insertions_parser',Path(project)/'tools/HksSemanticAdapter/HksSemanticAdapter.py')
    reduced=after;policy=[]
    required={'id','sourceBefore','sourceAfter','targetBefore','targetAfter','insertedText'}
    seen=set()
    for row in resolutions:
        require(set(row)==required,'UNKNOWN_POLICY_FIELDS')
        require(isinstance(row['id'],str) and row['id'] and row['id'] not in seen,'DUPLICATE_POLICY_ID')
        seen.add(row['id'])
        values=[row[key] for key in required if key!='id']
        require(all(isinstance(value,str) and value for value in values),'EMPTY_FRAGMENT')
        add=row['insertedText'];sa=row['sourceAfter'];ta=row['targetAfter']
        require(sa.count(add)==1 and sa.replace(add,'',1)==row['sourceBefore'],'SOURCE_IS_NOT_EXACT_INSERTION')
        require(ta.count(add)==1 and ta.replace(add,'',1)==row['targetBefore'],'TARGET_IS_NOT_SAME_INSERTION')
        require(bool(parser.lex_hks(add)),'INSERTION_HAS_NO_RUNTIME_TOKENS')
        require(before.count(row['sourceBefore'])==1 and reduced.count(sa)==1,'SOURCE_FRAGMENT_MISSING_OR_AMBIGUOUS')
        require(current.count(row['targetBefore'])==1,'TARGET_FRAGMENT_MISSING_OR_AMBIGUOUS')
        require(current.count(ta)==0,'INSERTION_ALREADY_PRESENT_USE_REPEAT_READBACK')
        reduced=reduced.replace(sa,row['sourceBefore'],1)
        policy.append(dict(row))
    # All other source edits still go through the unchanged conflict detector.
    merged,residual_evidence=merge_function_delta(parser,name,before,reduced,current)
    strict_result=merged
    for row in policy:
        require(merged.count(row['targetBefore'])==1,'STRICT_MERGE_CHANGED_REVIEWED_ANCHOR')
        merged=merged.replace(row['targetBefore'],row['targetAfter'],1)
    restored=merged
    for row in reversed(policy):
        require(restored.count(row['targetAfter'])==1,'OUTPUT_INSERTION_AMBIGUOUS')
        restored=restored.replace(row['targetAfter'],row['targetBefore'],1)
    require(restored==strict_result,'TARGET_TOKENS_CHANGED_OUTSIDE_REVIEWED_INSERTIONS')
    rebuilt=reduced
    for row in reversed(policy):
        require(rebuilt.count(row['sourceBefore'])==1,'SOURCE_RECONSTRUCTION_AMBIGUOUS')
        rebuilt=rebuilt.replace(row['sourceBefore'],row['sourceAfter'],1)
    require(rebuilt==after,'ACCEPTED_SOURCE_DELTA_CHANGED')
    # The existing function-scoped parser enforces one unchanged signature and
    # rejects top-level or secondary-function escape in the constructed result.
    checked,reopen_evidence=merge_function_delta(parser,name,current,merged,current)
    require(checked==merged,'CONSTRUCTED_FUNCTION_DID_NOT_REOPEN')
    proof={'status':'PASS','function':name,'sourceBeforeSha256':digest(before),
           'sourceAfterSha256':digest(after),'targetBeforeSha256':digest(current),
           'targetAfterSha256':digest(merged),'strictResidualSha256':digest(strict_result),
           'policies':policy,'acceptedInsertionBytesPreserved':True,
           'allOtherEditsThroughUnchangedStrictMerger':True,
           'targetPreservedAfterRemovingAcceptedInsertions':True}
    return merged,proof
