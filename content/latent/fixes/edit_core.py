"""Run the quest reset only in the hub. Read the original header
below, from data/RecluseLatent.h.base every run.

LocalRewardForge::TickImpl calls recluse_latent::HubReset() on every tick (next to lottery::Hub / quest::Hub, which check the hub
themselves). HubReset only skipped the training ground: everywhere else it reset the quest whenever it had stacks or was shown, i.e.
on every tick of a run. So each residue pushed the count to 1 and the next tick put it back to 0 and hid the line (the 50 ms poll's
prevResidueMask was zeroed too, so the same 0.3 s residue effect counted again and again, still never more than ~1). The +0.1 %
per stack damage never applied either. In the training ground Inside() returned first, so it looked fine there.
Fix: HubReset resets only at the Roundtable Hold (quest::atHub, set by quest::Hub right before it). Fixture 8 covers both cases.
usage: py -3 -I scripts/edit_core.py"""
from pathlib import Path
W = Path(__file__).resolve().parent.parent
S = W / 'out'
S.mkdir(exist_ok=True)


def edit(name, pairs):
    p = S / name
    t = (W / 'data' / f'{name}.base').read_bytes().decode('utf-8')
    crlf = '\r\n' in t
    t = t.replace('\r\n', '\n')
    for old, new in pairs:
        assert t.count(old) == 1, (name, old[:70], t.count(old))
        t = t.replace(old, new)
    if crlf:
        t = t.replace('\n', '\r\n')
    p.write_bytes(t.encode('utf-8'))


edit('RecluseLatent.h', [
 ("inline void HubReset() noexcept {\n"
  "    if (training_ground::Inside()) return;\n"
  "    if (witchStacks.load(std::memory_order_relaxed) || witchShown.load(std::memory_order_relaxed)) {\n",
  "// Called on every tick; resets only at the Roundtable Hold. it used to reset on every tick of a run as well (only the training\n"
  "// ground was skipped), so 魔女之路 never got past 1 stack outside the training ground.\n"
  "inline void HubReset() noexcept {\n"
  "    if (training_ground::Inside()) return;\n"
  "    if (!quest::atHub.load(std::memory_order_relaxed)) return;\n"
  "    if (witchStacks.load(std::memory_order_relaxed) || witchShown.load(std::memory_order_relaxed)) {\n"),
 ("    // Quest View v10 & v9 ABI sizes\n",
  "    // HubReset keeps the stacks during a run and clears them at the Roundtable Hold only\n"
  "    {\n"
  "        const bool hubWas = quest::atHub.load();\n"
  "        quest::atHub.store(false);\n"
  "        witchStacks.store(7u); witchShown.store(true);\n"
  "        HubReset();\n"
  "        const bool keptInRun = witchStacks.load() == 7u && witchShown.load();\n"
  "        quest::atHub.store(true);\n"
  "        HubReset();\n"
  "        const bool clearedAtHub = witchStacks.load() == 0u && !witchShown.load();\n"
  "        quest::atHub.store(hubWas);\n"
  "        if (!keptInRun || !clearedAtHub) return 9;\n"
  "    }\n"
  "    // Quest View v10 & v9 ABI sizes\n"),
])
print('RecluseLatent.h edited')
