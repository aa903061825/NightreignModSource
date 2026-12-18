// Export the production model for the offline PARAM/event generator; no copied formulas.
#include "abyss_model.h"
#include "abyss_protocol.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
static void Text(std::ostream& out,const char* text){out<<'"';for(const unsigned char* p=(const unsigned char*)text;*p;++p){if(*p=='"'||*p=='\\')out<<'\\';out<<char(*p);}out<<'"';}
static void Panel(std::ostream& o,const abyss::RunPanel& p){
 o<<"{\"mutation\":"<<p.mutation<<",\"skyThunder\":"<<p.skyThunder<<",\"rune\":"<<p.rune<<",\"flask\":"<<p.flask<<",\"stamina\":"<<p.stamina<<",\"ultimate\":"<<p.ultimate<<",\"heal\":"<<p.heal<<",\"statusResist\":"<<p.statusResist<<",\"erosion\":"<<p.erosion<<",\"attack\":"<<p.attack<<",\"health\":"<<p.health<<",\"damageTaken\":"<<p.damageTaken<<",\"boostLayers\":"<<p.boostLayers<<",\"weakenLayers\":"<<p.weakenLayers<<'}';
}
int wmain(int argc,wchar_t** argv){try{
 using namespace abyss;if(argc!=2)throw std::invalid_argument("usage: AbyssModelDump <new-output.json>");
 const std::filesystem::path path(argv[1]);if(std::filesystem::exists(path))throw std::runtime_error("output already exists");
 std::ofstream o(path,std::ios::binary);if(!o)throw std::runtime_error("cannot create model export");o<<std::setprecision(17)<<std::boolalpha;
 o<<"{\"schemaVersion\":2,\"optionCount\":"<<kOptionCount<<",\"payloadBits\":"<<kProtocolPayloadBits<<",\"reservedBits\":"<<kProtocolReservedBits<<",\"modeFlag\":"<<NetworkFlag(0)<<",\"versionFlag\":"<<kVersionFlag<<",\"hubFlag\":"<<kHubFlag<<",\"rewardCurve\":"<<kRewardCurve<<",\"rewardFloor\":"<<kRewardFloor<<",\"options\":[";
 for(size_t i=0;i<kOptionCount;++i){const auto& x=kOptions[i];if(i)o<<',';o<<"{\"index\":"<<i<<",\"name\":";Text(o,x.name);o<<",\"summary\":";Text(o,x.summary);o<<",\"boostSummary\":";if(x.boostSummary)Text(o,x.boostSummary);else o<<"null";o<<",\"period\":"<<int(x.period)<<",\"category\":"<<int(x.category)<<",\"effect\":"<<int(x.effect)<<",\"perLayer\":"<<x.perLayer<<",\"reward\":"<<x.reward<<",\"cap\":"<<int(x.cap)<<",\"boostCap\":"<<int(x.boostCap)<<",\"boostPerLayer\":"<<x.boostPerLayer<<",\"boostCost\":"<<x.boostCost<<",\"boostDifficultyWeight\":"<<x.boostDifficultyWeight<<",\"networkFirstFlag\":"<<NetworkFlag(i<kFieldOptionCount?1+int(i)*kProtocolBitsPerOption:kSwitchBits[i-kFieldOptionCount].bit)<<",\"difficultyWeight\":"<<x.difficultyWeight<<",\"layers\":[";
  for(int n=MinLayer(i);n<=MaxLayer(i);++n){Layers layers{};layers[i]=int8_t(n);if(n>MinLayer(i))o<<',';o<<"{\"layer\":"<<n<<",\"stored\":"<<(n-MinLayer(i))<<",\"run\":";Panel(o,ScaleRun(layers));o<<'}';}o<<"]}";
 }o<<"],\"maximum\":";Layers maximum{};for(size_t i=0;i<kOptionCount;++i)maximum[i]=kOptions[i].cap;Panel(o,ScaleRun(maximum));o<<"}\n";o.close();if(!o)throw std::runtime_error("model export write failed");std::cout<<"MODEL_EXPORT_PASS options="<<kOptionCount<<std::endl;return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}}
