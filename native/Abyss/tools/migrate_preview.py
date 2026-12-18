"""Adapt the author's real D3D12 preview and GPU readback to phase-1 Layers and actual PARAM inputs."""
from pathlib import Path
import argparse,re,hashlib,json
import cpp_edit as cpp

INPUTS=r'''
struct PreviewParamMemory {
    void* data=nullptr;size_t size=0;
    bool Load(const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);if(!in)return false;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),{});
        size=bytes.size();if(!size)return false;
        data=VirtualAlloc(nullptr,size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
        if(!data)return false;memcpy(data,bytes.data(),size);return true;
    }
    std::span<uint8_t> Span(){return {static_cast<uint8_t*>(data),size};}
    ~PreviewParamMemory(){if(data)VirtualFree(data,0,MEM_RELEASE);}
};
static bool ParsePreviewLayers(const std::string& text,abyss::Layers& layers){
    if(text.find(',')==std::string::npos){char* end=nullptr;long n=strtol(text.c_str(),&end,10);if(!end||*end||n<0||n>50)return false;layers.fill(uint8_t(n));return abyss::ValidLayers(layers);}
    std::istringstream in(text);std::string part;size_t i=0;
    while(std::getline(in,part,',')){if(i>=layers.size())return false;char* end=nullptr;long n=strtol(part.c_str(),&end,10);if(!end||*end||n<0||n>abyss::kOptions[i].cap)return false;layers[i++]=uint8_t(n);}
    return i==layers.size();
}
'''

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--author',type=Path,required=True);ap.add_argument('--work',type=Path,required=True);a=ap.parse_args()
    root=Path(__file__).resolve().parents[1];original=(a.author/'src/preview_main.cpp').read_text(encoding='utf-8-sig');s=original
    s=s[s.index('#include <windows.h>'):]
    s='// Authorized author D3D12 host, adapted to EldenNR phase 1. --params must name actual decrypted PARAM files.\n'+s
    s=s.replace('#include "abyss_rank.h"','#include "abyss_rank.h"\n#include "param_patch.h"\n#include <filesystem>\n#include <fstream>\n#include <sstream>\n#include <cstring>')
    s=s.replace('static constexpr int kFrames = 2;',INPUTS+'\nstatic constexpr int kFrames = 2;')
    s=s.replace('    case WM_KEYDOWN:\n        switch (wp) {','    case WM_KEYDOWN:\n        if (lp & (1LL << 30)) return 0; // repeat is implemented once in the layer UI\n        switch (wp) {')
    s=s.replace("        case 'F': gIn.commit = true; break;","        case 'F': gIn.commit = true; break;\n        case 'R': gIn.reset = true; break;")
    s=s.replace('    case WM_MOUSEMOVE:', '    case WM_MOUSEWHEEL:\n        gIn.wheel += GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;\n        return 0;\n    case WM_MOUSEMOVE:')
    s=s.replace('if (pressed(XINPUT_GAMEPAD_Y)) gIn.commit = any = true;','if (pressed(XINPUT_GAMEPAD_Y)) gIn.reset = any = true;\n    if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) gIn.coarseLeft = any = true;\n    if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) gIn.coarseRight = any = true;\n    gIn.leftHeld = gIn.leftHeld || (now & XINPUT_GAMEPAD_DPAD_LEFT);\n    gIn.rightHeld = gIn.rightHeld || (now & XINPUT_GAMEPAD_DPAD_RIGHT);')
    s=s.replace('    int oaths = -1;','    abyss::Layers requestedLayers{}; bool haveLayers=false; std::string paramDir;')
    s=s.replace('bool dialog = false, locked = false, pad = false, hosttest = false, hdr = false;','bool dialog = false, pad = false, hosttest = false, hdr = false;')
    s=re.sub(r'(?m)^    bool (asceticPreview|chainPreview).*\n','',s)
    s=s.replace('    int points = 1150;','    uint64_t points = 1150;')
    s=s.replace('else if (a == "--oaths") oaths = atoi(next().c_str());','else if (a == "--layers") {haveLayers=ParsePreviewLayers(next(),requestedLayers);if(!haveLayers)return 11;}\n        else if (a == "--params") paramDir=next();')
    s=re.sub(r'(?m)^        else if \(a == "--(?:locked|ascetic|chain)"\).*\n','',s)
    s=s.replace('points = atoi(next().c_str())','points = _strtoui64(next().c_str(),nullptr,10)')
    s=s.replace('L"漫步深渊 — UI Preview"','L"EldenNR 深渊 — 作者界面离线预览"')
    s=s.replace('ABYSS_WALK_OPEN','ELDENNR_ABYSS_PREVIEW_OPEN').replace('abyss_walk.dll','EldenNR-Abyss.dll').replace('abyss_walk.ini','EldenNR-Abyss.ini')
    s=s.replace('MessageBoxA(hwnd, core.error.c_str(), "Abyss UI preview", MB_ICONERROR);','if(shot.empty())MessageBoxA(hwnd, core.error.c_str(), "Abyss UI preview", MB_ICONERROR);\n        else {std::ofstream error(shot+".error.txt");error<<core.error;}')
    lo=s.index('    if (asceticPreview) core.ui.mode');hi=s.index('    if (!bgPak.empty())',lo)
    s=s[:lo]+'''    PreviewParamMemory spInput,correctInput;
    ParamPatcher param;
    if(!paramDir.empty()){
        const std::filesystem::path p(paramDir);
        if(!spInput.Load(p/L"SpEffectParam.param")||!correctInput.Load(p/L"ChaosMatchingCorrectParam.param")||
           !param.AttachForTest(spInput.Span(),correctInput.Span()))return 12;
        core.ui.baseline=param.Baseline();
    }else if(!shot.empty())return 13; // screenshot evidence cannot fabricate a baseline
    if(haveLayers)core.ui.layers=requestedLayers;
'''+s[hi:]
    s=s.replace('    sortieState.visible = sortie > 0;','    sortieState.visible = sortie > 0;\n    sortieState.nighterReady = true; // explicit preview fixture, not a gameplay probe\n    sortieState.deepNightConfirmed = true;\n    sortieState.effectsReady = core.ui.baseline.ready;')
    s=s.replace('core.ui.DebugSortieFocus(asceticPreview ? kModeAscetic : kModeWalk)','core.ui.DebugSortieFocus(kModeWalk)')
    lo=s.index('        r.oaths = core.ui.oaths;');hi=s.index('        r.walkerBefore =',lo)
    s=s[:lo]+'''        r.layers=core.ui.layers;
        r.victory=resultKind=="win";
        r.abandoned=resultKind=="quit";
        r.stage=resultKind=="fail2"?2:resultKind=="fail3"?3:1;
        r.score=abyss::DifficultyPoints(r.layers);
        r.before=points;r.earned=r.victory?abyss::WinPoints(r.layers):0;
        r.after=abyss::AddPoints(r.before,r.earned);
'''+s[hi:]
    # Open restores the user's last choices; preview CLI selection is applied after that.
    s=s.replace('    core.ui.DebugSetFocus(focus);','    if(haveLayers)core.ui.layers=requestedLayers;\n    core.ui.DebugSetFocus(focus);')
    s=s.replace('    core.ui.chainRule = true;\n    if (chainPreview) core.ui.AnnounceChain();\n','')
    s=s.replace('core.ui.onCommit = [](uint32_t m) { OutputDebugStringA(("abyss commit " + std::to_string(m) + "\\n").c_str()); };','core.ui.onCommit = [](const abyss::Layers& value) { OutputDebugStringA(("EldenNR Abyss difficulty=" + std::to_string(abyss::DifficultyPoints(value)) + "\\n").c_str()); };')
    s=s.replace('        PollPad(padPrev);','        gIn.shift=(GetAsyncKeyState(VK_SHIFT)&0x8000)!=0;\n        gIn.leftHeld=(GetAsyncKeyState(VK_LEFT)&0x8000)!=0;\n        gIn.rightHeld=(GetAsyncKeyState(VK_RIGHT)&0x8000)!=0;\n        PollPad(padPrev);')
    s=s.replace('if (pad) gIn.padActive = true, gIn.left = frame == 1;','if (pad) gIn.padActive = true;')
    s=s.replace('        hudState.oaths = core.ui.oaths;\n        hudState.mode = core.ui.mode;\n        hudState.chain = chainPreview;','        hudState.layers = core.ui.layers;')
    s=s.replace('            SaveBackbuffer(gBack[bi], shot.c_str());\n            break;','''            if(!SaveBackbuffer(gBack[bi],shot.c_str()))return 14;
            std::ofstream evidence(shot+".json");
            evidence<<"{\\"renderer\\":\\"author-D3D12-GPU-readback\\",\\"realFrame\\":true,\\"gameLaunched\\":false,\\"width\\":"<<W
                <<",\\"height\\":"<<H<<",\\"baselineSource\\":"<<core.ui.baseline.sourceRow
                <<",\\"difficultyPoints\\":"<<abyss::DifficultyPoints(core.ui.layers)<<",\\"layers\\":[";
            for(size_t j=0;j<core.ui.layers.size();++j){if(j)evidence<<',';evidence<<int(core.ui.layers[j]);}evidence<<"]}";
            break;''')
    for token in ('oaths','asceticPreview','chainPreview','kModeAscetic','r.chain','r.forgiven','LossPoints','abyss_rank::Clamp'):
        if token in s:raise ValueError('Excluded preview reference survived: '+token)
    (root/'src/preview_main.cpp').write_text(s,encoding='utf-8')
    (a.work/'preview-port-provenance.json').write_text(json.dumps({'authorSha256':hashlib.sha256(original.encode()).hexdigest(),
        'outputSha256':hashlib.sha256(s.encode()).hexdigest(),'retained':['D3D12 swapchain host','command queues/fences','actual GPU readback','optional DLL hook host'],
        'changed':['layer inputs','actual PARAM baseline','new input mappings','single-mode settlement','screenshot evidence sidecar']},indent=2),encoding='utf-8')
    print('PREVIEW_PORT_OK chars='+str(len(s)))
if __name__=='__main__':main()
