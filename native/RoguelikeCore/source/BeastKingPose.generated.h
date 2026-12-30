#pragma once
namespace beast_ride::king {
inline constexpr int Bones = 154, Links = 5;
inline constexpr short Parent[Bones] = {-1,0,1,2,0,4,5,0,7,7,7,10,10,12,13,13,13,16,16,18,16,20,21,20,23,20,25,20,12,12,12,10,10,32,33,33,33,36,36,38,36,40,41,40,43,40,45,40,32,32,32,10,51,52,53,54,55,56,7,58,59,59,59,59,63,63,59,66,66,66,66,66,66,72,72,72,72,72,77,78,77,80,80,80,80,84,84,86,84,88,84,90,84,92,84,94,77,96,77,98,66,100,100,100,100,104,104,104,104,104,109,109,111,112,113,114,100,66,117,117,117,117,117,122,123,122,125,125,125,125,129,129,131,129,133,129,135,129,137,129,139,122,141,122,143,59,59,0,147,148,149,147,151,152};
inline constexpr short Neck[Links] = {100,104,109,111,112};                              // Neck Neck1 Neck2 Head Jaw
inline constexpr short Own[2][Links] = {{70,63,61,64,8}, {71,145,62,65,9}};   // the same for the left and the right head: bones without skin, see scripts/KingModel.cs
inline constexpr short Need[20] = {0,7,8,9,58,59,61,62,63,64,65,66,70,71,100,104,109,111,112,145};                                   // these and everything above them, parents first
inline constexpr short Spine2 = 66;
inline constexpr float SpineRest[4] = {0.544302f, 0.489286f, -0.485228f, 0.478423f};                                                  // Spine2 in the standing beast
inline constexpr float Snout[3] = {-0.262608f, 0.0103953f, 0.964847f}, Skull[3] = {0.96437f, -0.0304031f, 0.262806f}, JawMost = 1.2883f;   // in the Head bone; the jaw opens about its own -Y
inline constexpr float LowHead[7][3] = {{-0.195f, -0.0113f, 1.0047f}, {-0.1857f, 0.0271f, 0.9816f}, {-0.2048f, 0.035f, 0.9452f}, {-0.2459f, -0.0347f, 0.9343f}, {-0.2333f, 0.0352f, 0.9349f}, {-0.2743f, 0.0087f, 0.9265f}, {0.3738f, -0.1601f, -0.1137f}};
inline constexpr float LowJaw[7][3] = {{0.7864f, 0.0001f, 0.1895f}, {0.7819f, 0.f, 0.2069f}, {0.7809f, 0.0156f, 0.189f}, {0.7811f, 0.0067f, 0.1716f}, {0.7773f, -0.0123f, 0.1701f}, {0.7771f, 0.0126f, 0.1711f}, {0.3357f, -0.1068f, 0.0644f}};
}
