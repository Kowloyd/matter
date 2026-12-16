#include "../Source/Core/MatterSynth.h"
#include <cstdio>
using namespace matter;
int main(){
  MatterSynth s; s.prepare(48000,512); s.setSeed(1);
  for(int eng=0;eng<3;++eng){
    for(int k=0;k<3;++k) s.setEnabled(k,k==eng);
    s.reset();
    std::vector<float> L(512),R(512); double sum=0; float pk=0; int blocks=48000*3/512;
    for(int b=0;b<blocks;++b){
      MidiEvent ev[3]; int ne=0;
      if(b==0){ ev[ne++]={0,MidiType::NoteOn,0,60,0.8f}; ev[ne++]={100,MidiType::NoteOn,0,67,0.8f}; }
      if(b==60){ ev[ne++]={0,MidiType::NoteOff,0,60,0}; ev[ne++]={0,MidiType::NoteOff,0,67,0}; }
      s.process(L.data(),R.data(),512,ev,ne);
      for(int i=0;i<512;++i){sum+=L[i]*L[i]; pk=std::max(pk,std::fabs(L[i]));}
    }
    printf("%s rms=%.4f peak=%.3f voices=%d nan=%llu load=%.3f\n", s.slots[eng].engine->name(), sqrt(sum/(blocks*512)), pk, s.slots[eng].engine->activeVoices(), (unsigned long long)s.nanEvents, s.peakLoad);
  }
}
