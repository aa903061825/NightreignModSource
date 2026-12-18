# 永夜／深渊分开原生列表的 ✓ 只打在房主选的那一行；队友邀请卡／角标、

# 用法：py -3 -I patch_curse_row.py <Abyss 源码的 src 目录>。按 LF 匹配，写回时保留原换行风格。
import sys
from pathlib import Path

SRC = Path(sys.argv[1])


def edit(rel, pairs):
    p = SRC / rel
    raw = p.read_bytes().decode('utf-8')
    crlf = '\r\n' in raw
    t = raw.replace('\r\n', '\n')
    for old, new in pairs:
        n = t.count(old)
        assert n == 1, (rel, old[:70], n)
        t = t.replace(old, new)
    if crlf:
        t = t.replace('\n', '\r\n')
    p.write_bytes(t.encode('utf-8'))
    print('edited', rel, 'crlf' if crlf else 'lf')


edit('abyss_native_status.h', [
    ('    std::atomic<bool> partyEternal{false};\n',
     '    std::atomic<bool> partyEternal{false};\n'
     '    std::atomic<bool> partyCurse{false};   // the chosen row is 深渊 (3001), not 永夜: only that row takes the ✓\n'),
    ('        if(party){   // 深夜\'s chosen look as the game gave it (it binds first), else the plain chosen look\n',
     '        // 深夜\'s chosen look as the game gave it (it binds first), else the plain chosen look; the other custom row keeps its own\n'
     '        if(party&&(abyss_entry::Id(copy)==abyss_menu::kCurseMenuId)==partyCurse.load(std::memory_order_relaxed)){\n'),
])

edit('abyss_native_departure.h', [
    ('inline const char* Message(Error error){switch(error){\n',
     'inline const char* Message(Error error,bool curse=false){switch(error){\n'),
    (' case Error::PeersUnready:return "还在等队友同步永夜设置，这次没有出发，请再试一次。";\n',
     ' case Error::PeersUnready:return curse?"还在等队友同步深渊设置，这次没有出发，请再试一次。":"还在等队友同步永夜设置，这次没有出发，请再试一次。";\n'),
    (' case Error::DialogRetired:return "出击菜单变了，请重新打开永夜。";\n',
     ' case Error::DialogRetired:return curse?"出击菜单变了，请重新打开深渊。":"出击菜单变了，请重新打开永夜。";\n'),
    (' case Error::AuthorityLost:return "房主或队伍有变化，这次的永夜设置已取消。";\n',
     ' case Error::AuthorityLost:return curse?"房主或队伍有变化，这次的深渊设置已取消。":"房主或队伍有变化，这次的永夜设置已取消。";\n'),
])

edit('abyss_ui.h', [
    ('    bool chosen=false;     // the owner already confirmed 永夜: the badge says so; the room only looks and points\n',
     '    bool chosen=false;     // the owner already confirmed 永夜: the badge says so; the room only looks and points\n'
     '    bool curse=false;      // the owner\'s screen / choice is 深渊\'s: the card and badge say 深渊\n'),
])

edit('abyss_party_invite.inc', [
    ('TextMid(bold_, 27, tx + 8, y + 40, Alpha(C_TEXT, ca), st.chosen ? "确认了永夜" : "打开了永夜");\n',
     'TextMid(bold_, 27, tx + 8, y + 40, Alpha(C_TEXT, ca), st.chosen ? (st.curse ? "确认了深渊" : "确认了永夜") : (st.curse ? "打开了深渊" : "打开了永夜"));\n'),
    ('TextMid(body_, 21, tx + TextW(body_, 21, lead), ay, Alpha(C_ABYSS, ba), "永夜");\n',
     'TextMid(body_, 21, tx + TextW(body_, 21, lead), ay, Alpha(C_ABYSS, ba), st.curse ? "深渊" : "永夜");\n'),
])

edit('abyss_ui.cpp', [
    ('    const char* status=st.depart==2?"出击":\n        !st.effectsReady?"正在准备永夜":"正在前往永夜";\n',
     '    const char* status=st.depart==2?"出击":\n        !st.effectsReady?(curse.on?"正在准备深渊":"正在准备永夜"):(curse.on?"正在前往深渊":"正在前往永夜");\n'),
])

edit('dll_main.cpp', [
    ('static constexpr const char* kDeepNightMissing="深夜没有准备好，永夜现在没法出发，请重启游戏后再试。";\n',
     'static constexpr const char* kDeepNightMissing="深夜没有准备好，永夜现在没法出发，请重启游戏后再试。";\n'
     'static constexpr const char* kDeepNightMissingCurse="深夜没有准备好，深渊现在没法出发，请重启游戏后再试。";\n'),
    ('static constexpr const char* kPartyNeedsSeamless="这个模式下永夜不能组队，请一个人出发。";\n',
     'static constexpr const char* kPartyNeedsSeamless="这个模式下永夜不能组队，请一个人出发。";\n'
     'static constexpr const char* kPartyNeedsSeamlessCurse="这个模式下深渊不能组队，请一个人出发。";\n'),
    ('        gCore.ui.SetCommitError(kDeepNightMissing);return false;\n',
     '        gCore.ui.SetCommitError(curse.on?kDeepNightMissingCurse:kDeepNightMissing);return false;\n'),
    ('        gCore.ui.SetCommitError(kPartyNeedsSeamless);return false;\n',
     '        gCore.ui.SetCommitError(curse.on?kPartyNeedsSeamlessCurse:kPartyNeedsSeamless);return false;\n'),
    ('    return abyss_departure::Message(error);\n',
     '    return abyss_departure::Message(error,gCommitCurse.on);\n'),
    ('            AutoAbort(abyss_departure::Message(abyss_departure::Error::DialogRetired));return false;\n',
     '            AutoAbort(abyss_departure::Message(abyss_departure::Error::DialogRetired,gCommitCurse.on));return false;\n'),
    ('        else if(!coop.allAck)message="队友还没收到永夜设置，这次没有出发，等队友准备好再试。";\n',
     '        else if(!coop.allAck)message=gCommitCurse.on?"队友还没收到深渊设置，这次没有出发，等队友准备好再试。":"队友还没收到永夜设置，这次没有出发，等队友准备好再试。";\n'),
    ('            AutoAbort("有队友在你按确定后才进房间，这次没有出发。再按一次确定，大家就都能进永夜。");return false;\n',
     '            AutoAbort(gCommitCurse.on?"有队友在你按确定后才进房间，这次没有出发。再按一次确定，大家就都能进深渊。":\n'
     '                "有队友在你按确定后才进房间，这次没有出发。再按一次确定，大家就都能进永夜。");return false;\n'),
    ('AutoAbort(st.nighterReady?abyss_departure::Message(abyss_departure::Error::DialogRetired):kDeepNightMissing);\n',
     'AutoAbort(st.nighterReady?abyss_departure::Message(abyss_departure::Error::DialogRetired,gCommitCurse.on):\n'
     '                gCommitCurse.on?kDeepNightMissingCurse:kDeepNightMissing);\n'),
    ('    return std::to_string(missing)+"位队友没连上永夜，出发后"+who+"是普通深夜。";\n',
     '    return std::to_string(missing)+"位队友没连上"+(gCommitCurse.on?"深渊":"永夜")+"，出发后"+who+"是普通深夜。";\n'),
    ('    {   // ✓ on 永夜 in the native list while the party\'s choice is 永夜 (it rides on 深夜\'s ID 100).\n',
     '    {   // ✓ on the chosen row (永夜 or 深渊) in the native list while the party\'s choice is ours (both ride on 深夜\'s ID 100).\n'),
    ('        if(abyss_status::runtime.partyEternal.exchange(eternal)!=eternal){\n'
     '            // The host\'s choice reached this guest: the read-only settings close for the native ready check.\n'
     '            const bool closed=gClient&&eternal&&(gCore.ui.Visible()||gCore.sy.Visible());if(closed){gCore.ui.Close();gCore.sy.Close();}\n'
     '            Log("ABYSS_PARTY_CHECK|on=%u|role=%s|token=%u|stage=%d|guest_settings_closed=%u",unsigned(eternal),gClient?"client":"host",p.packet.token,int(p.packet.stage),unsigned(closed));\n'
     '        }\n',
     '        // 永夜 and 深渊 both depart as 永夜; the proposal (guest) or this commit (host) says which row was picked.\n'
     '        const bool curse=eternal&&(gClient?p.packet.curse.on:gCommitCurse.on);\n'
     '        const bool curseChanged=abyss_status::runtime.partyCurse.exchange(curse)!=curse;\n'
     '        const bool changed=abyss_status::runtime.partyEternal.exchange(eternal)!=eternal;\n'
     '        if(changed||curseChanged){\n'
     '            // The host\'s choice reached this guest: the read-only settings close for the native ready check.\n'
     '            const bool closed=changed&&gClient&&eternal&&(gCore.ui.Visible()||gCore.sy.Visible());if(closed){gCore.ui.Close();gCore.sy.Close();}\n'
     '            Log("ABYSS_PARTY_CHECK|on=%u|curse=%u|role=%s|token=%u|stage=%d|guest_settings_closed=%u",unsigned(eternal),unsigned(curse),gClient?"client":"host",p.packet.token,int(p.packet.stage),unsigned(closed));\n'
     '        }\n'),
    ('        inv.host=gPartyView.Host();inv.pad=gInvitePadHints;inv.key=gInviteKey;\n',
     '        inv.host=gPartyView.Host();inv.pad=gInvitePadHints;inv.key=gInviteKey;\n'
     '        inv.curse=inv.hostOpen&&CurseRoomForMember();\n'),
])
