// Dense local moves: 11 counters, then the six skill clips. Counter 13 (index 6, a straight
// thrust without an arc) is no longer dealt; its slot stays so that peers keep the same numbers.
// The public number, original animation slot and animation source are distinct.
// 128..131: normal, peace and both strength cuts. 132: native BaseWheel. 133: the sealed skill;
// older clients drop both.
inline constexpr U8 Normal=11,Peace=12,Strength=13,Follow=14,Wheel=15,Sealed=16,MoveCount=17;
inline constexpr U8 Dealt[]={0,1,2,3,4,5,7,8,9,10};
inline constexpr U8 WireNumber[]={1,3,5,6,9,11,13,14,15,21,22,128,129,130,131,132,133};
inline constexpr U8 ClipSlot[]={0,2,4,5,7,8,9,10,11,3,6,12,13,14,15,16,17};
inline constexpr U32 HitMs[]={383,433,400,433,383,400,167,367,367,433,383,1088,1373,2085,1714,1088,1088};
inline constexpr U8 Source[]={0,2,4,5,7,8,6,10,11,21,22};
inline constexpr float AimBias[]={0.071f,-0.014f,-0.009f,0.051f,-0.025f,-0.036f,0.082f,0.068f,0.095f,-0.07541477959661226f,-0.20520964404903547f};
inline constexpr U8 HitFrames[]={23,26,24,26,23,24,10,22,22,26,23};
static_assert(std::size(ClipSlot)==MoveCount && std::size(WireNumber)==MoveCount && std::size(HitMs)==MoveCount);
static_assert(std::size(Source)==Normal && std::size(HitFrames)==Normal && std::size(AimBias)==Normal);
