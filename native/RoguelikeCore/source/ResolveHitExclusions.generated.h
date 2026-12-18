#pragma once
namespace resolve_hit {
inline bool AbilityAttack(unsigned id) noexcept {
 switch(id){
 case 12002070u:
 case 12002071u:
 case 12002072u:
 case 12002073u:
 case 12982032u:
 case 12982033u:
 case 89722021u:
 case 89742010u:
 case 89742011u:
 case 89742012u:
 case 89763000u:
 case 89764102u:
 case 89765000u:
 case 89765100u:
 case 89767100u:
 case 89767101u:
 case 89767102u:
 case 89767103u:
 case 89767104u:
 case 89768600u:
 case 89778000u:
 case 89778001u:
 case 89780000u:
 return true;
 default:return false;
 }
}
}
