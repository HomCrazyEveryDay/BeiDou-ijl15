    {
        auto bounds=WeatherScene::MapBounds(&fieldA,Native);
        check(bounds.left==-400&&bounds.top==-300&&bounds.right==400&&bounds.bottom==300,"missing VR properties use native foothold padding");
        // Real El Nath XML has no VR properties. Its foothold extent is
        // (-4000,-835,1930,300); +F0 is a smaller camera-center range.
        *reinterpret_cast<RECT*>(physicalSpace+0x24)={-4000,-835,1930,300};
        bounds=WeatherScene::MapBounds(&fieldA,Native);
        check(bounds.left==-4020&&bounds.top==-895&&bounds.right==1950&&bounds.bottom==400,"El Nath map range remains intact before camera shrink");
        setMapBounds(-400,-300,400,300);
        *reinterpret_cast<RECT*>(fieldA.bytes+0xf0)={0,0,0,0};
        bounds=WeatherScene::MapBounds(&fieldA,Native);
        check(bounds.left==-400&&bounds.bottom==300,"a stationary camera does not erase the map rectangle");
        // Real COM sprites, camera and UI layers with native-layout window data.
        // Tests half-transparent windows separately from their visible 30px art.
        unsigned char fakeWindow[0x100]{},fakeStatus[0xd20]{};
        void* uiTable[19]{};uiTable[10]=reinterpret_cast<void*>(VisibleWindow);
        DWORD node[5]{},statusNode[5]{};
        auto shade=RenderLayer(canvas.p,-300,-200,0);
        Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(shade.p,0xe0)(shade.p,0x80ffffff));
        *reinterpret_cast<void***>(fakeWindow+4)=uiTable;
        *reinterpret_cast<void**>(fakeWindow+0x18)=shade.p;
        *reinterpret_cast<int*>(fakeWindow+0x24)=150;*reinterpret_cast<int*>(fakeWindow+0x28)=130;
        node[4]=DWORD(fakeWindow);*reinterpret_cast<void**>(Native(0x00bf1658))=&node[4];
        auto scope=WeatherScene::Capture(bounds,gr,800,600,Native);
        check(scope.exclusions.size()==1&&scope.exclusions[0].left==-300&&scope.exclusions[0].top==-200&&scope.exclusions[0].right==-150,"native window coordinates become world exclusion rectangles");
        Check(Method<HRESULT(__stdcall*)(void*,int)>(shade.p,0x11c)(shade.p,0));
        check(WeatherScene::Capture(bounds,gr,800,600,Native).exclusions.empty(),"hidden windows do not leave dead weather regions");
        Check(Method<HRESULT(__stdcall*)(void*,int)>(shade.p,0x11c)(shade.p,1));
        // StatusBar's native window is huge; only its expanded chat / quickslots
        // and the actual 71px bottom bar are excluded.
        auto statusCanvas=Canvas(800,578);
        auto statusLayer=RenderLayer(statusCanvas.p,-400,-278,0);
        *reinterpret_cast<DWORD*>(fakeStatus)=Native(0x00b3ba80);
        *reinterpret_cast<void***>(fakeStatus+4)=uiTable;
        *reinterpret_cast<void**>(fakeStatus+0x18)=statusLayer.p;
        *reinterpret_cast<int*>(fakeStatus+0x24)=800;*reinterpret_cast<int*>(fakeStatus+0x28)=578;
        *reinterpret_cast<int*>(fakeStatus+0xcfc)=96;*reinterpret_cast<int*>(fakeStatus+0xd10)=1;
        statusNode[4]=DWORD(fakeStatus);node[2]=DWORD(statusNode);
        // CConfig is a different object; the status bar is identified by its
        // native vtable, not by a misleading singleton name in another hook.
        *reinterpret_cast<void**>(Native(0x00bebf9c))=physicalSpace;
        scope=WeatherScene::Capture(bounds,gr,800,600,Native);
        check(scope.exclusions.size()==3&&scope.bounds.bottom==229,"chat, quickslot and HUD geometry avoid full-screen status window");
        check(scope.exclusions[1].top==133&&scope.exclusions[2].top==149,"native 507/chat height and 427/quickslot top are respected");
        *reinterpret_cast<int*>(fakeStatus+0xd00)=1;*reinterpret_cast<int*>(fakeStatus+0xd10)=0;
        scope=WeatherScene::Capture(bounds,gr,800,600,Native);
        check(scope.exclusions.size()==1,"transparent status window does not mask the game with minimized chat");
        // The live native window list also contains CWndMan itself (B3F13C),
        // with viewport-sized dimensions and an empty visible layer. It owns
        // the UI coordinate system; it is not an occluding game dialog.
        DWORD managerNode[5]{};
        auto managerCanvas=Canvas(800,600);
        auto managerLayer=RenderLayer(managerCanvas.p,-400,-300,0);
        *reinterpret_cast<DWORD*>(windowManager)=Native(0x00b3f13c);
        *reinterpret_cast<void***>(windowManager+4)=uiTable;
        *reinterpret_cast<void**>(windowManager+0x18)=managerLayer.p;
        *reinterpret_cast<int*>(windowManager+0x24)=800;*reinterpret_cast<int*>(windowManager+0x28)=600;
        managerNode[4]=DWORD(windowManager);statusNode[2]=DWORD(managerNode);
        scope=WeatherScene::Capture(bounds,gr,800,600,Native);
        check(scope.exclusions.size()==1,"native full-screen window manager must not mask the weather");
        Check(Method<HRESULT(__stdcall*)(void*,int)>(scene.p,0x11c)(scene.p,0));
        Check(Method<HRESULT(__stdcall*)(void*,int)>(ui.p,0x11c)(ui.p,0));
        setMapBounds(-320,-260,320,180);
        for(int mode:{1,2}) {
            auto weather=WorldPacket(100000000,mode);WorldEnvironment::HandlePacket(weather.data(),weather.size());Frame();
            for(int frame=0;frame<5;++frame) {
                Sleep(35);Frame();auto actual=sample();int weatherPixels=0;
                auto trace=[&](int x,int y) {
                    printf("clip sky=%d frame=%d x=%d y=%d rgba=%08x count=%u failures=%u\n",mode,frame,x,y,actual[y*800+x],unsigned(particles.size()),particleRetry.failures);
                    const auto clipping=WeatherScene::Capture(particleMapBounds,gr,800,600,Native);
                    for(size_t k=0;k<particles.size();++k) {
                        auto& p=weatherSimulation.particles[k];auto layer=particles[k].layer.p;
                        int lx=Int(layer,0x20)+400,ly=Int(layer,0x28)+300;
                        if(std::abs(lx-x)<p.width+10&&std::abs(ly-y)<p.height+40)
                            printf("near #%u layer=%d,%d sim=%.1f,%.1f wh=%d,%d art=%d/%d velocity=%.1f,%.1f target=%.1f,%.1f generation=%u/%u respawn=%d visibility=%.3f color=%08x native=%08x tick=%lu now=%lu gr=%ld\n",unsigned(k),lx,ly,p.x+400,p.y+300,p.width,p.height,p.art,particles[k].art,p.vx,p.vy,p.x+p.vx*.05f+400,p.y+p.vy*.05f+300,p.generation,particles[k].generation,int(p.respawned),WeatherParticles::Visibility(p,clipping.bounds,clipping.exclusions,.05f),particles[k].color,unsigned(Int(layer,0xdc)),particleTick,GetTickCount(),Int(gr,0x14));
                    }
                };
                for(int y=0;y<600;++y)for(int x=0;x<800;++x) {
                    bool lit=(actual[y*800+x]&0xffffff)!=0;
                    if(x<80||x>=720||y<40||y>=480) {
                        if(lit)trace(x,y);
                        check(!lit,"real weather pixels never cross map bounds or HUD");
                    }
                    else if(x>=100&&x<250&&y>=100&&y<230) {
                        if(x>=130||y>=130){if(lit)trace(x,y);check(!lit,"no rain/snow leaks through transparent parts of a window");}
                    } else if(lit)++weatherPixels;
                }
                check(weatherPixels>30,"actual smooth rain/snow pixels are visible across the scene");
                if(frame==4) {
                    char executable[MAX_PATH]{};GetModuleFileNameA(nullptr,executable,MAX_PATH);
                    std::string path(executable);path=path.substr(0,path.find_last_of("\\/"))+"/weather-"+std::to_string(mode)+".ppm";
                    std::ofstream preview(path,std::ios::binary);preview<<"P6\n800 600\n255\n";
                    for(auto pixel:actual){char rgb[]={char(pixel>>16),char(pixel>>8),char(pixel)};preview.write(rgb,3);}
                }
            }
            check(particles.size()==weatherSimulation.particles.size(),"graphics and simulation pools stay aligned after resize");
        }
        // Read the newly uploaded raw pixels through PCOM, not the source vector.
        auto soft=WeatherParticles::MakeArt(2,8);auto texture=WeatherCanvas(soft);
        std::set<unsigned> uploadedAlpha;
        for(int y=0;y<soft.height;++y)for(int x=0;x<soft.width;++x)
            uploadedAlpha.insert(Pixel(texture.p,x,y,soft.width,soft.height)>>24);
        std::set<unsigned> sourceAlpha;for(auto px:soft.pixels)sourceAlpha.insert(px>>24);
        if(uploadedAlpha!=sourceAlpha){printf("source alpha %u uploaded %u\n",unsigned(sourceAlpha.size()),unsigned(uploadedAlpha.size()));for(auto a:uploadedAlpha)printf("%u ",a);puts("");}
        check(uploadedAlpha==sourceAlpha&&uploadedAlpha.size()>4&&uploadedAlpha.count(0),"PCOM preserves true snow alpha gradients");
        *reinterpret_cast<void**>(Native(0x00bf1658))=nullptr;
        *reinterpret_cast<void**>(windowManager+0x18)=nullptr;
        setMapBounds(-400,-300,400,300);
        Check(Method<HRESULT(__stdcall*)(void*,int)>(scene.p,0x11c)(scene.p,1));
        Check(Method<HRESULT(__stdcall*)(void*,int)>(ui.p,0x11c)(ui.p,1));
        WorldEnvironment::HandlePacket(rain.data(),rain.size());Frame();
    }
