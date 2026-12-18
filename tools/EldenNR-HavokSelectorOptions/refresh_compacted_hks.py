#!/usr/bin/env python3
"""Refresh only a previously frozen compact-route insertion in an HKS variant.

The published variant is never overwritten. Its old insertion must exactly
match the retained integration evidence. All variant-only bytes outside that
insertion survive; the maintained producer gate reviews the decompacted source.
"""
from __future__ import annotations
import argparse
from pathlib import Path
from types import SimpleNamespace
import compact_selectors as compact


def refresh(args) -> dict:
    legacy=compact.read_json(args.legacy_integration)
    compact.need(legacy.get('status')=='PASS' and legacy.get('reverseDeltaByteIdentical') is True,'legacy integration proof required')
    compact.need(compact.sha(args.input)==args.expected_sha256,'variant input identity')
    compact.need(not args.output.exists() and not args.report.exists() and not args.decompacted.exists(),'new variant outputs required')
    original=legacy['originalFunction'].encode('utf-8')
    inserted=legacy['insertedLua'].encode('utf-8')
    raw=args.input.read_bytes()
    compact.need(raw.count(inserted)==1,'published variant does not contain the exact prior insertion')
    before=raw.replace(inserted,original,1)
    compact.need(before.replace(original,inserted,1)==raw and before.count(original)==1,'variant reverse delta identity')
    args.decompacted.parent.mkdir(parents=True,exist_ok=True)
    args.decompacted.write_bytes(before)
    integrated=args.report.with_name(args.report.stem+'-integration.json')
    compact.integrate_hks(SimpleNamespace(project=args.project,plan=args.plan,input=args.decompacted,
        expected_sha256=compact.sha(args.decompacted),output=args.output,report=integrated))
    new=compact.read_json(integrated)['insertedLua'].encode('utf-8')
    actual=args.output.read_bytes()
    compact.need(actual==raw.replace(inserted,new,1),'variant-only bytes changed')
    result={'schema':'EldenNR.RefreshCompactedHks.v1','status':'PASS','input':str(args.input),
            'inputSha256':compact.sha(args.input),'output':str(args.output),'outputSha256':compact.sha(args.output),
            'previousIntegration':str(args.legacy_integration),'previousIntegrationSha256':compact.sha(args.legacy_integration),
            'newIntegration':str(integrated),'newIntegrationSha256':compact.sha(integrated),
            'decompacted':str(args.decompacted),'decompactedSha256':compact.sha(args.decompacted),
            'variantBytesOutsideReviewedInsertionUnchanged':True,'gameplayVerified':False}
    compact.write_json(args.report,result)
    print('HKS_VARIANT_REFRESH_PASS',result['outputSha256'])
    return result


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ('project','plan','input','output','report','legacy-integration','decompacted'):
        ap.add_argument('--'+name,type=Path,required=True)
    ap.add_argument('--expected-sha256',required=True)
    refresh(ap.parse_args())


if __name__=='__main__':main()
