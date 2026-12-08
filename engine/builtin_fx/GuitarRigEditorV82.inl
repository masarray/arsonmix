// Included in GuitarRigEditor. Existing processor ownership and ACK path remain canonical.
    bool usesPrecisionChrome() const noexcept {return usesHardwareChrome()&&precision_.ready();}
    float canvasWidth() const noexcept {return usesPrecisionChrome()?forge82::canvasW:1320.f;}
    float canvasHeight() const noexcept {return usesPrecisionChrome()?forge82::canvasH:880.f;}
    juce::Rectangle<int> scaled82(forge65::Rect b) const noexcept {
        return b.transformedBy(juce::AffineTransform::scale(float(getWidth())/forge82::canvasW,float(getHeight())/forge82::canvasH)).getSmallestIntegerContainer();
    }
    void layout82(){
        using namespace forge82;
        preset_.setVisible(false);presetHit_.setBounds(scaled82({588,26,344,48}));
        for(unsigned i=0;i<2;++i)bankButtons_[i].setBounds(scaled82(bank(i)));
        rigPower_.setBounds(scaled82({1302,23,166,48}));scale_.setBounds(scaled82({1554,25,43,44}));
        close_.setBounds(scaled82({1602,25,44,44}));studio_.setBounds(scaled82(nav(0)));
        for(unsigned i=1;i<7;++i){navButtons_[i-1].setVisible(i<=4);if(i<=3)navButtons_[i-1].setBounds(scaled82(nav(i)));}
        navButtons_[3].setBounds(scaled82({1260,109,368,48}));
        const bool overview=tab_==0,pedals=tab_==1;
        for(unsigned i=0;i<4;++i){
            focusButtons_[i].setBounds(scaled82(chain(i)));power_[i].setBounds(scaled82(modulePower(i)));library_[i].setBounds(scaled82(tone(i)));
            focusButtons_[i].setVisible(!dynamicChain());power_[i].setVisible(!dynamicChain());
            rigButtons_[i].setVisible(overview&&!dynamicBoardStage());
            const auto b=i<2?pedal(i,true):i==2?forge65::Rect{685,203,900,197}:forge65::Rect{920,409,254.6f,108.97f};
            rigButtons_[i].setBounds(scaled82(b));
        }
        for(unsigned i=0;i<3;++i)sliders_[i].setBounds(scaled82(pedals?forge65::knob(0,i,pedal(0,false)):ampKnob(i)));
        driveSlider_.setBounds(scaled82(forge65::knob(1,0,pedal(1,false))));
        stomp_.setBounds(scaled82(forge65::stompFace(forge65::stomp(0,pedal(0,false)))));
        driveStomp_.setBounds(scaled82(forge65::stompFace(forge65::stomp(1,pedal(1,false)))));
        ampRocker_.setBounds(scaled82({1158,429,82,62}));
        for(auto& b:rigButtons_)if(overview)b.toFront(false);
        for(auto& b:power_)b.toFront(false);
        for(unsigned i=0;i<2;++i)auditionButtons_[i].setBounds(scaled82({1010.f+155.f*i,548,145,28}));
        status_.setBounds(scaled82({1355,753,258,25}));status_.setFont(juce::Font(juce::FontOptions(12.f*getWidth()/forge82::canvasW)));
        status_.setJustificationType(juce::Justification::centredRight);
        layoutDynamicBoard();
        presetMenu_.setBounds(getLocalBounds());libraryMenu_.setBounds(getLocalBounds());
        if(presetMenu_.isVisible())presetMenu_.toFront(false);
        if(libraryMenu_.isVisible())libraryMenu_.toFront(false);
    }
    void refresh82(){
        const bool pedals=tab_==1,amp=tab_==2;
        studio_.setToggleState(tab_==0,juce::dontSendNotification);
        for(unsigned i=1;i<7;++i)navButtons_[i-1].setToggleState(tab_==i&&i<=3,juce::dontSendNotification);
        const auto m=pedals?0u:ampIndex(draft_);const unsigned role=pedals?0u:2u;knobsLook_.image=pedals?forge_.goldcap:precision_.knob;knobsLook_.pedal=pedals;knobsLook_.precisionCap=amp;
        for(unsigned i=0;i<3;++i){
            sliders_[i].setVisible((pedals&&!dynamicBoardStage())||amp);sliders_[i].setValue(draft_.blocks[m].values[i],juce::dontSendNotification);
            sliders_[i].setTitle(controlNames_[role][i]);sliders_[i].setDoubleClickReturnValue(true,armix::guitarfx::factoryTone(0).blocks[role].values[i]);sliders_[i].repaint();
        }
        driveSlider_.setVisible(pedals&&!dynamicBoardStage());driveSlider_.setValue(draft_.blocks[1].values[0],juce::dontSendNotification);
        stomp_.setVisible(pedals&&!dynamicBoardStage());driveStomp_.setVisible(pedals&&!dynamicBoardStage());ampRocker_.setVisible(amp);
        refreshForgeStates();refreshDynamicBoard();layout82();
    }
    void paint82(juce::Graphics& g){
        using namespace forge82;using forge65::image;
        const juce::Graphics::ScopedSaveState saved(g);
        g.addTransform(juce::AffineTransform::scale(float(getWidth())/canvasW,float(getHeight())/canvasH));
        const auto ink=juce::Colour(0xffe2e4e2),muted=juce::Colour(0xffaeb5b6),gold=juce::Colour(0xffedc58b);
        const auto left=juce::Justification::centredLeft,right=juce::Justification::centredRight;
        auto label=[&](juce::String s,Rect b,float z,juce::Colour c,juce::Justification j=juce::Justification::centred){forge82::text(g,s,b,z,c,j);};
        auto tile=[&](unsigned m,Rect b,bool overview=false){
            if(m==2){image(g,precision_.amp,b);if(overview){for(unsigned i=0;i<3;++i)cap(g,precision_.knob,{824.f+284.f*i,338,40,40},draft_.blocks[2].values[i]);}}
            else paintForgeGear(g,m,b,false);
        };
        image(g,precision_.chassis,{0,0,canvasW,canvasH});g.setColour(juce::Colour(0xb8090b0d));g.fillRect(Rect{0,0,canvasW,canvasH});
        g.setColour(juce::Colour(0xff777c80));g.drawRoundedRectangle(Rect{2,2,1668,801},15,.8f);
        if(g.clipRegionIntersects(juce::Rectangle<int>{0,0,1672,176})){
            image(g,precision_.header,{7,7,1658,85});g.setColour(juce::Colour(0x800c0e11));g.fillRoundedRectangle(Rect{7,7,1658,85},9);
            g.setColour(juce::Colour(0xff9b805a));g.fillRect(14.f,90.f,1644.f,1.f);image(g,precision_.signature,{44,14,492,64});
            label("PRESET",{589,6,344,19},15,ink);image(g,precision_.preset,{588,26,344,48});
            const auto name=selectedPreset_>0?juce::String(armix::guitarfx::factoryToneNames[std::size_t(selectedPreset_-1)]):juce::String("Custom / saved state");
            label(name,{603,26,284,48},20,ink);hardwareIcon(g,{900,42,14,14},0);
            label(selectedPreset_>0?"FACTORY TONE":"USER TONE",{951,24,90,19},10,muted);
            label(selectedPreset_>0?juce::String(selectedPreset_).paddedLeft('0',2)+" / 04":juce::String("CUSTOM"),{951,45,90,19},13,gold);
            for(unsigned i=0;i<2;++i){const bool on=i==displayBank();image(g,on?precision_.keyOn:precision_.keyOff,bank(i));label(i==0?"A":"B",bank(i),25,on?gold:ink);}
            label(processor_.auditionActive()?"TRY":"A/B",{1110,30,56,34},13,muted);
            const bool on=hostOverlay_==HostOverlay::none;image(g,on?precision_.rigOn:precision_.rigOff,{1302,23,166,48});
            hardwareIcon(g,{1324,37,20,20},4);label(on?"RIG ON":hostOverlay_==HostOverlay::slot?"BYPASS":hostOverlay_==HostOverlay::global?"GLOBAL OFF":hostOverlay_==HostOverlay::rack?"RACK OFF":"UNAVAILABLE",{1345,23,113,48},18,on?gold:muted);
            image(g,precision_.fit,{1554,25,43,44});hardwareIcon(g,{1565.5f,37,20,20},2);
            image(g,close_.isDown()?precision_.closePressed:close_.isOver()?precision_.closeHover:precision_.close,{1602,25,44,44});
            constexpr const char* tabs[]={"RIG","PEDALS","AMP","CAB"};
            for(unsigned i=0;i<4;++i){image(g,i==tab_?precision_.navOn:precision_.navOff,nav(i));label(tabs[i],nav(i),18,i==tab_?gold:ink);}
            image(g,libraryMenu_.isVisible()?precision_.navOn:precision_.navOff,{1260,109,368,48});label("LIBRARY",{1260,109,350,48},17,gold);hardwareIcon(g,{1487,126,14,14},1);
        }
        if(g.clipRegionIntersects(juce::Rectangle<int>{34,177,1604,359})){
            if(tab_!=2){panel(g,{38,181,1596,350});image(g,precision_.stage,{40,183,1592,346});g.setColour(juce::Colour(0x75101416));g.fillRoundedRectangle(Rect{40,183,1592,346},10);}
            if(dynamicBoardStage()){paintBoardStage(g);}
            else if(tab_==0){
                tile(0,pedal(0,true));tile(1,pedal(1,true));tile(2,{685,203,900,197},true);tile(3,{920,409,254.6f,108.97f});
                label("RIG OVERVIEW",{64,186,435,20},12,gold,left);image(g,precision_.ampWordmark,{1079,247,112,26});image(g,precision_.ampCaption,{1037,289,196,10.5f});
                for(unsigned i=0;i<3;++i)label(controlNames_[2][i],{804.f+284.f*i,319,80,16},11,ink);
                label("CABINET FIR",{1210,440,330,22},14,ink,left);label(juce::String(armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::cabinet))+" / 65 taps",{1210,466,340,20},12,muted,left);
                label("EDIT ANY DEVICE IN THE SIGNAL PATH",{64,502,540,19},12,muted,left);
            }else if(tab_==1){
                image(g,forge_.patch,{513,333,249,139});paintForgeGear(g,0,pedal(0,false),true);paintForgeGear(g,1,pedal(1,false),true);
                label("PEDALBOARD",{65,198,200,24},14,gold,left);label("Signal conditioning",{65,228,200,20},12,muted,left);
                label("SILENT GATE",{1090,218,480,25},18,ink,left);
                const auto& v=draft_.blocks[0].values;
                const std::array<juce::String,3> values{{juce::String(-80.f+50.f*v[0],0)+" dB",juce::String(120.f*v[1],0)+" ms",juce::String(12.f+228.f*v[2],0)+" ms"}};
                constexpr const char* labels[]={"Threshold","Hold","Release"};
                for(unsigned i=0;i<3;++i){label(labels[i],{1090,256.f+30.f*i,210,21},14,muted,left);label(values[i],{1350,256.f+30.f*i,220,21},14,gold,right);}
                g.setColour(juce::Colour(0xff444948));g.fillRect(1090.f,350.f,480.f,1.f);
                label(armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::drive),{1090,371,480,25},18,ink,left);label("Drive amount",{1090,409,210,21},14,muted,left);
                label(juce::String(draft_.blocks[1].values[0]*100.f,0)+"%",{1350,409,220,21},14,gold,right);
                label("Click the footswitch to bypass a pedal.",{1090,459,480,32},13,muted,left);
            }else if(tab_==2){
                image(g,precision_.amp,{38,181,1596,350});
                image(g,precision_.ampWordmark,{719.5276f,238.8691f,235.2568f,54.8066f});image(g,precision_.ampCaption,{693.812f,309.9922f,285.4016f,15.25f});
                label(armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::amplifier),{64,204,360,24},14,gold,left);
                label("INPUT",{138,386,130,26},16,ink);image(g,precision_.jack,{176,423,55,55});
                for(unsigned i=0;i<3;++i){label(controlNames_[2][i],{393.f+275.f*i,386,148,26},18,ink);label(juce::String(draft_.blocks[ampIndex(draft_)].values[i]*100.f,0)+"%",{513.f+275.f*i,446,60,20},12,gold,left);}
                const bool enabled=acceptedEnabled(ampIndex(draft_));
                image(g,enabled?precision_.ledOn:precision_.ledOff,{1189,437,20,20});label(enabled?"AMP ON":"AMP OFF",{1158,466,82,22},13,enabled?gold:muted);
                analogPeak(g,precision_.meter,{1300,399,278,104},needle_);
            }else{
                tile(3,{120,201,680,291.04f});
                label(armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::cabinet),{878,223,680,42},30,ink,left);label("Original algorithmic cabinet filter",{880,273,650,24},16,muted,left);
                label("SPEAKER",{880,329,140,20},12,muted,left);label(armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::speaker),{1050,329,460,22},17,gold,left);
                label("MICROPHONE",{880,350,140,20},12,muted,left);label(armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::microphone),{1050,350,460,22},17,gold,left);
                label("STATUS",{880,368,140,20},12,muted,left);label(acceptedEnabled(cabIndex(draft_))?"Enabled":"Bypassed",{1050,368,460,22},17,gold,left);
                label("Cabinet bypass is available in the signal chain.",{880,429,650,26},14,muted,left);
                label("LIBRARY / MODEL CATALOG: algorithmic voicings, not sampled IRs.",{880,464,650,26},13,muted,left);
            }
        }
        if(g.clipRegionIntersects(juce::Rectangle<int>{34,547,1604,171})){
            panel(g,{34,547,1604,171});label("SIGNAL PATH",{52,552,185,20},12,gold,left);label("SERIAL  /  "+juce::String(int(draft_.count))+" MODULES",{1390,552,227,20},12,muted,right);
            const bool audition=processor_.auditionActive();
            const bool busy=(auditionPaintState_&4u)!=0;
            label(audition?(busy?"AUDITION / AWAITING DSP ACK":processor_.auditionOriginal()?"AUDITION / A / ORIGINAL":"AUDITION / B / CANDIDATE"):"COMPARE TONES / STORED A/B",{310,550,455,26},12,audition?gold:muted,left);
            paintBoardButton(g,boardEdit_,{790,548,200,28});
            for(unsigned i=0;i<2;++i){
                const Rect b{1010.f+155.f*i,548,145,28};const auto& button=auditionButtons_[i];const bool enabled=button.isEnabled();
                {juce::Graphics::ScopedSaveState save(g);g.setOpacity(enabled?1.f:.42f);image(g,i==0&&enabled?precision_.navOn:precision_.navOff,b);}
                if(enabled&&(button.isOver()||button.isDown())){g.setColour(gold.withAlpha(button.isDown()?.15f:.07f));g.fillRoundedRectangle(b.reduced(2.f),3.f);}
                label(button.getButtonText(),b,12,enabled?(i==0?gold:ink):muted);
            }
            const bool wet=hostOverlay_==HostOverlay::none;g.setColour(wet?juce::Colour(0xffb58b52):juce::Colour(0xff626b6c));g.fillRect(100.f,625.f,1472.f,2.f);
            forge65::signalEndpoint(g,{100,625,70,2},linkIn_,true);forge65::signalEndpoint(g,{1502,625,70,2},linkOut_,false);
            label("IN",{50,608,55,32},15,ink);label("OUT",{1570,608,50,32},15,ink);
            if(dynamicChain())paintDynamicChain(g,wet);
            else {
            const char* labels[]={"SILENT GATE",armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::drive),armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::amplifier),armix::guitarfx::gearName(draft_,armix::guitarfx::GearCategory::cabinet)};constexpr float center[]={269,638,1020,1373};
            for(unsigned i=0;i<4;++i){
                tile(i,chainArt(i));const bool selected=tab_!=0&&focus_==i;const bool enabled=acceptedEnabled(i);
                label(labels[i],{center[i]-140,679,280,20},14,selected?gold:ink);
                const bool pending=pendingBlock(i);
                const auto b=modulePower(i);image(g,precision_.power,b);image(g,enabled&&wet?precision_.ledOn:precision_.ledOff,{b.getX()+5,b.getY()+7,9,9});
                if(pending){g.setColour(juce::Colour(0xffffb54f));g.fillEllipse({b.getX()+6,b.getY()+8,7,7});}
                label(pending?"WAIT":enabled?"ON":"OFF",{b.getX()+15,b.getY(),35,23},10,pending?juce::Colour(0xffffb54f):enabled?gold:muted);
                if(selected){g.setColour(gold.withAlpha(.65f+.35f*opticalPaint_[i]));g.fillRoundedRectangle(Rect{center[i]-90,705,180,2},1);}
            }
            }
        }
        if(g.clipRegionIntersects(juce::Rectangle<int>{34,731,1604,58})){
            panel(g,{34,731,1604,58});label("FACTORY TONES",{51,738,135,20},11,gold,left);
            for(unsigned i=0;i<4;++i){image(g,selectedPreset_==int(i)+1?precision_.navOn:precision_.navOff,tone(i));label(armix::guitarfx::factoryToneNames[i],tone(i),13,selectedPreset_==int(i)+1?gold:ink);}
            label("IN",{917,735,43,19},11,muted,left);label("OUT",{1133,735,43,19},11,muted,left);
            auto db=[](const MeterLane& m){return m.db<=-120?juce::String("-"):juce::String(m.db)+" dBFS";};
            label(db(meterIn_),{964,735,161,19},10,muted,right);label(db(meterOut_),{1180,735,161,19},10,muted,right);
            OpticalMeter::shared().paint(g,{917,752,210,19.272f},meterIn_);OpticalMeter::shared().paint(g,{1133,752,210,19.272f},meterOut_);
            label("I/O PEAK",{1350,736,264,19},11,muted,right);
        }
    }
