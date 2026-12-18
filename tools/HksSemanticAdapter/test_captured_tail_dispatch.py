import json,pathlib,tempfile,unittest
import SourceDispatchAudit as audit

class CapturedTailTests(unittest.TestCase):
    def test_exact_capture_chain_and_rejected_changed_inputs(self):
        with tempfile.TemporaryDirectory() as directory:
            root=pathlib.Path(directory);base=root/'base.hks';spec=root/'spec.json';source=root/'source.hks';profile=root/'profile.json';harness=root/'harness.lua'
            original='function Callback(x) return x+1 end'
            anchor='function Anchor() end'
            base.write_text(original+'\n'+anchor)
            units=[dict(kind='local',name='TESTOriginal',source='local TESTOriginal = Callback'),dict(kind='function',name='Callback',source='function Callback(x) return TESTOriginal(x)*2 end')]
            spec.write_text(json.dumps(dict(privatePrefix='TEST',anchorFunction=dict(name='Anchor',source=anchor),requiredFunctions={'Callback':original},units=units)))
            source.write_text(base.read_text()+'\n\n'+'\n\n'.join(u['source'] for u in units)+'\n')
            harness.write_text('return "capture\\t"..Callback(3).."\\t8"')
            def ref(path):return dict(path=str(path),sha256=audit.sha(path.read_bytes()))
            p=dict(schema='EldenNR.HksSourceDispatchAudit.v1',functions=['Callback'],luaRuntime='LUPA_LUA51_V1',harness=harness.name,harnessSha256=audit.sha(harness.read_bytes()),capturedTail=dict(base=ref(base),spec=ref(spec)))
            profile.write_text(json.dumps(p))
            self.assertFalse(audit.run(source,profile,root/'pass.json',root/'unused.dll'))
            clean=source.read_text();source.write_text(clean+'error("must never execute")')
            with self.assertRaisesRegex(ValueError,'postimage'):audit.run(source,profile,root/'bad.json',root/'unused.dll')
            source.write_text(clean);base.write_text(base.read_text()+' ')
            with self.assertRaisesRegex(ValueError,'input changed'):audit.run(source,profile,root/'bad.json',root/'unused.dll')

    def test_default_duplicate_selection_still_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root=pathlib.Path(directory);source=root/'source.hks';profile=root/'profile.json';harness=root/'harness.lua'
            source.write_text('function F() return 1 end\nfunction F() return 2 end')
            harness.write_text('return "x\\t"..F().."\\t2"')
            profile.write_text(json.dumps(dict(schema='EldenNR.HksSourceDispatchAudit.v1',functions=['F'],harness=harness.name,harnessSha256=audit.sha(harness.read_bytes()))))
            with self.assertRaisesRegex(ValueError,'ambiguous'):audit.run(source,profile,root/'out.json',root/'unused.dll')

if __name__=='__main__':unittest.main()
