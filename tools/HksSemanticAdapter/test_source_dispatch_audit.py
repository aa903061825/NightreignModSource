"""Guard the opt-in literal/syntax adapters and read-only report boundary."""
import json,pathlib,tempfile,unittest
from unittest.mock import patch
import SourceDispatchAudit as audit


class SourceDispatchAuditTests(unittest.TestCase):
    def literals(self,source,profile):
        tokens,decls=audit.parse(source)
        return audit.isolated_literals(source,tokens,decls,profile)

    def test_default_selects_no_main_chunk_literals(self):
        self.assertEqual([],self.literals('N=1\nM={1,2}\n',{}))

    def test_opt_in_only_top_level_literal_inputs(self):
        source='N=1\nif FALSE then\nHIDDEN=3\nend\nfunction F()\nINSIDE=2\nend\nM={name="ok",map={0,2}}\n'
        got=self.literals(source,{'literalTables':['M'],'includeTopLevelNumericConstants':True})
        self.assertEqual(['M','N'],[x['name'] for x in got])

    def test_literal_calls_and_conditional_tables_rejected(self):
        for source in ('M={f()}\n','M={map=engineValue}\n','if FALSE then\nM={1}\nend\n','obj.M={1}\n'):
            with self.subTest(source=source),self.assertRaises(ValueError):
                self.literals(source,{'literalTables':['M']})

    def test_simple_length_and_vararg_pack_only(self):
        source='function F(...) local a={...}; return #a end -- #ignored\n'
        lowered,count=audit.lua50_selected_compat(source)
        self.assertEqual(2,count)
        self.assertIn('local a=arg; return table.getn(a)',lowered)
        self.assertTrue(lowered.endswith('-- #ignored\n'))
        for complex_source in ('return #a[1]','return #a.x','return #(a)','return #{1}'):
            with self.subTest(source=complex_source),self.assertRaises(ValueError):
                audit.lua50_selected_compat(complex_source+'\n')

    def test_report_cannot_replace_source(self):
        with tempfile.TemporaryDirectory() as directory:
            source=pathlib.Path(directory)/'source.hks';source.write_text('function F() return 1 end\n')
            before=source.read_bytes()
            with self.assertRaisesRegex(ValueError,'overwrite an input'):
                audit.run(source,pathlib.Path(directory)/'absent.json',source,pathlib.Path(directory)/'absent.dll')
            self.assertEqual(before,source.read_bytes())

    def test_native_lua51_modulo_and_length_without_lowering(self):
        result,identity=audit.execute_lua51('local a={3,5}; return tostring((#a+5)%3)')
        self.assertEqual('1',result)
        self.assertEqual('LUPA_LUA51_V1',identity['kind'])
        self.assertEqual([5,1],identity['version'])

    def test_native_lua51_hides_external_libraries_and_python(self):
        result,_=audit.execute_lua51('return tostring(io==nil and os==nil and package==nil and require==nil and python==nil and debug==nil and coroutine==nil)')
        self.assertEqual('true',result)

    def test_native_lua51_end_to_end_and_incompatible_lowering(self):
        with tempfile.TemporaryDirectory() as directory:
            root=pathlib.Path(directory);source=root/'source.hks';profile=root/'profile.json';harness=root/'harness.lua';report=root/'report.json'
            source.write_text('error("main chunk must not run")\nfunction F() local a={3,5}; return (#a+5)%3 end\n')
            harness.write_text('return "modulo\\t"..tostring(F()).."\\t1"')
            p=dict(schema='EldenNR.HksSourceDispatchAudit.v1',functions=['F'],luaRuntime='LUPA_LUA51_V1',harness=harness.name,harnessSha256=audit.sha(harness.read_bytes()))
            profile.write_text(json.dumps(p));before=source.read_bytes()
            self.assertFalse(audit.run(source,profile,report,root/'unused.dll'))
            self.assertEqual('PASS',json.loads(report.read_text())['status'])
            self.assertEqual(before,source.read_bytes())
            p['syntaxLowering']='HKS_SELECTED_LUA51_TO_LUA50_V1';profile.write_text(json.dumps(p))
            with self.assertRaisesRegex(ValueError,'cannot use'):
                audit.run(source,profile,root/'rejected.json',root/'unused.dll')

    def test_default_lua50_still_executes_the_lowered_callback(self):
        with tempfile.TemporaryDirectory() as directory:
            root=pathlib.Path(directory);source=root/'source.hks';profile=root/'profile.json';harness=root/'harness.lua';report=root/'report.json'
            source.write_text('error("main chunk must not run")\nfunction F(...) local a={...}; return #a end\n')
            harness.write_text('return "count\\t"..tostring(F(3,5)).."\\t2"')
            p=dict(schema='EldenNR.HksSourceDispatchAudit.v1',functions=['F'],syntaxLowering='HKS_SELECTED_LUA51_TO_LUA50_V1',harness=harness.name,harnessSha256=audit.sha(harness.read_bytes()))
            profile.write_text(json.dumps(p));before=source.read_bytes()
            dll=pathlib.Path(audit.__file__).parents[1]/'DSLuaDecompiler/LuaCompiler/LuaNative/lua502.dll'
            self.assertFalse(audit.run(source,profile,report,dll))
            output=json.loads(report.read_text())
            self.assertEqual('LUA50_DLL_V1',output['luaRuntime']['kind'])
            self.assertEqual(before,source.read_bytes())

    def test_native_lua51_report_cannot_overwrite_runtime_module(self):
        with tempfile.TemporaryDirectory() as directory:
            root=pathlib.Path(directory);source=root/'source.hks';profile=root/'profile.json';harness=root/'harness.lua';report=root/'runtime.pyd'
            source.write_text('function F() return 1 end\n');harness.write_text('return "runtime\\t1\\t1"')
            p=dict(schema='EldenNR.HksSourceDispatchAudit.v1',functions=['F'],luaRuntime='LUPA_LUA51_V1',harness=harness.name,harnessSha256=audit.sha(harness.read_bytes()))
            profile.write_text(json.dumps(p));report.write_bytes(b'protected-runtime');before=report.read_bytes()
            with patch.object(audit,'execute_lua51',return_value=('runtime\t1\t1',dict(kind='LUPA_LUA51_V1',module=str(report)))),self.assertRaisesRegex(ValueError,'runtime module'):
                audit.run(source,profile,report,root/'unused.dll')
            self.assertEqual(before,report.read_bytes())


if __name__=='__main__':unittest.main()
