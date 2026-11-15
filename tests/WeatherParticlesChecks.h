static void CheckWeatherParticles() {
    using namespace WeatherParticles;
    for(int width:{800,1024,1280,1366,1920})for(int sky:{1,2,4,5,6,7,8}) {
        Rect view{0,0,float(width),649};int histogram[16]{};int total=0;
        for(unsigned seed=1;seed<=8;++seed) {
            System model;model.Reset(sky,view,seed*0x7191u);
            check(model.particles.size()==Count(sky,view),"density is bounded at every resolution");
            float slow=1e9f,fast=0;
            for(auto& p:model.particles){slow=(std::min)(slow,p.vy);fast=(std::max)(fast,p.vy);}
            check(fast>slow*1.2f,"particle speeds differ");
            for(int frame=0;frame<180;++frame) {
                model.Step(1.f/30,view);
                for(auto& p:model.particles)if(Visibility(p,view,{},.05f)>0) {
                    int column=int(p.x/width*16);check(column>=0&&column<16,"visible particle stays inside scene");
                    ++histogram[column];++total;
                }
            }
        }
        for(int value:histogram)check(value>total/16*.40&&value<total/16*1.85,"multi-seed temporal occupancy has no columns or 1280 collapse");
    }
    Rect large{0,0,2000,2000};System a,b;a.Reset(2,large,55);b.Reset(2,large,55);
    a.particles[0].x=b.particles[0].x=500;a.particles[0].y=b.particles[0].y=500;
    for(int i=0;i<60;++i)a.Step(1.f/60,large);
    for(int i=0;i<30;++i)b.Step(1.f/30,large);
    check(std::fabs(a.particles[0].x-b.particles[0].x)<.2f&&std::fabs(a.particles[0].y-b.particles[0].y)<.2f,"motion is independent of frame interval");
    auto& p=a.particles[0];auto block=p.Bounds(.025f);
    check(Visibility(p,large,{block},.05f)==0,"transparent UI excludes swept particles");
    check(Visibility(p,{0,0,p.x,p.y},{},.05f)==0,"map borders exclude entire sprite");
    for(int sky:{1,2})for(int variant=0;variant<12;++variant) {
        auto art=MakeArt(sky,variant);std::set<unsigned> alpha;
        for(auto pixel:art.pixels)alpha.insert(pixel>>24);
        // The small far snow grain has four coverage levels; still require
        // transparent padding and multiple partial coverage values.
        check(alpha.count(0)&&alpha.size()>=4,"rain/snow have transparent margins and real alpha gradients");
    }
    puts("PASS weather distribution, speeds, time integration, exclusion and soft sprite art");
}
