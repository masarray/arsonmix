// Native ordered pedalboard, same canonical Program and M2 ACK. No new audio owner.
// Candidate Figma stage: 229:12055. Original legacy hardware remains available.
    static std::size_t ampIndex(const Program& p)noexcept{return armix::guitarfx::firstModuleIndex(p,Module::amplifier);}
    static std::size_t cabIndex(const Program& p)noexcept{return armix::guitarfx::firstModuleIndex(p,Module::cabinet);}
    bool dynamicChain()const noexcept{return usesPrecisionChrome()&&(boardEditing_||!armix::guitarfx::legacyRigLayout(draft_));}
    bool dynamicBoardStage()const noexcept{return dynamicChain()&&tab_<2;}
    std::size_t boardIndex()const noexcept{
        using namespace armix::guitarfx;
        const auto i=blockIndex(draft_,boardSelectedId_);
        return i<draft_.count&&pedalModule(draft_.blocks[i].module)?i:maxBlocks;
    }
    bool acceptedEnabled(std::size_t index)const noexcept{
        if(index>=draft_.count)return false;
        const auto j=armix::guitarfx::blockIndex(accepted_,draft_.blocks[index].id);
        return j<accepted_.count&&accepted_.blocks[j].module==draft_.blocks[index].module&&accepted_.blocks[j].enabled;
    }
    bool pendingBlock(std::size_t index)const noexcept{
        if(index>=draft_.count)return false;
        const auto j=armix::guitarfx::blockIndex(accepted_,draft_.blocks[index].id);
        return j>=accepted_.count||accepted_.blocks[j].module!=draft_.blocks[index].module||draft_.blocks[index].enabled!=accepted_.blocks[j].enabled;
    }
    std::size_t gearTarget(armix::guitarfx::GearCategory category)const noexcept{
        using namespace armix::guitarfx;
        if(category!=GearCategory::drive)return gearBlock(draft_,category);
        const auto index=boardIndex();
        if(dynamicChain()&&index<draft_.count&&draft_.blocks[index].module==Module::overdrive)return index;
        auto only=maxBlocks;
        for(std::size_t i=0;i<draft_.count;++i)if(draft_.blocks[i].module==Module::overdrive){
            if(only!=maxBlocks)return maxBlocks;only=i;
        }
        return only;
    }
    unsigned selectedGearId(armix::guitarfx::GearCategory category)const noexcept{
        using namespace armix::guitarfx;
        const auto i=gearTarget(category);return i<draft_.count?blockGearId(draft_.blocks[i],gearSlot(category)):gearModels;
    }
    void selectDynamicBlock(std::size_t i){
        if(i>=draft_.count)return;
        if(draft_.blocks[i].module==Module::amplifier){tab_=2;focus_=2;}
        else if(draft_.blocks[i].module==Module::cabinet){tab_=3;focus_=3;}
        else {boardSelectedId_=draft_.blocks[i].id;boardEditing_=true;tab_=1;focus_=0;}
        refreshWidgets();updateOpticalTargets();repaint();
    }
    void toggleBoardEditor(){
        if(boardEditing_&&tab_<2&&armix::guitarfx::legacyRigLayout(draft_)){boardEditing_=false;focus_=0;}
        else {boardEditing_=true;tab_=1;focus_=0;}
        refreshWidgets();updateOpticalTargets();repaint();
    }
    void editBoard(unsigned action){
        using namespace armix::guitarfx;
        Program next;const auto i=boardIndex(),amp=ampIndex(draft_);bool ok=false;
        std::uint32_t selected=boardSelectedId_;
        if(action<4){
            if(draft_.count>=maxBlocks||amp>=draft_.count)return;
            constexpr Module modules[]={Module::gate,Module::overdrive,Module::compressor,Module::tremolo};
            selected=processor_.allocatePedalId();
            if(selected)ok=insertPedal(draft_,modules[action],selected,draft_.blocks[amp].id,next);
        }else if(i<amp){
            if(action==4&&i>0)ok=movePedalBefore(draft_,selected,draft_.blocks[i-1].id,next);
            else if(action==5&&i+1<amp)ok=movePedalBefore(draft_,selected,draft_.blocks[i+2].id,next);
            else if(action==6){ok=removePedal(draft_,selected,next);if(ok)selected=next.count>2?next.blocks[std::min(i,std::size_t(next.count-3))].id:0;}
        }
        if(!ok||sameTone(next,draft_))return;
        draft_=next;boardSelectedId_=selected;boardEditing_=true;tab_=1;markCustom();dirty_=true;refreshWidgets();repaint();
    }
    void initDynamicBoard(){
        auto init=[this](juce::TextButton& b,const char* caption){
            b.setButtonText(caption);b.setTitle(caption);b.setLookAndFeel(&hitLook_);b.setClickingTogglesState(false);
            auto* button=&b;b.onStateChange=[this,button]{repaint(button->getBounds());};addChildComponent(b);
        };
        init(boardEdit_,"EDIT BOARD");boardEdit_.onClick=[this]{toggleBoardEditor();};
        init(boardSwitch_,"PEDAL ON");boardSwitch_.onClick=[this]{toggleBlock(boardIndex());};
        constexpr const char* actions[]={"+ GATE","+ DRIVE","+ COMP","+ TREM","MOVE LEFT","MOVE RIGHT","REMOVE"};
        for(unsigned i=0;i<boardActions_.size();++i){init(boardActions_[i],actions[i]);boardActions_[i].onClick=[this,i]{editBoard(i);};}
        for(unsigned i=0;i<boardRows_.size();++i){init(boardRows_[i],"Pedal");boardRows_[i].onClick=[this,i]{if(i+2<draft_.count)selectDynamicBlock(i);};}
        for(unsigned i=0;i<boardChainHits_.size();++i){
            init(boardChainHits_[i],"Select module");boardChainHits_[i].onClick=[this,i]{selectDynamicBlock(i);};
            init(boardChainPowers_[i],"Module power");boardChainPowers_[i].onClick=[this,i]{toggleBlock(i);};
        }
        boardLook_.image=forge_.goldcap;boardLook_.projected=true;boardLook_.pedal=true;
        for(unsigned p=0;p<boardKnobs_.size();++p){
            auto& k=boardKnobs_[p];k.premium=true;k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);k.setRange(0.,1.,.005);
            k.setRotaryParameters(juce::degreesToRadians(225.f),juce::degreesToRadians(495.f),true);
            k.setMouseDragSensitivity(180);k.setLookAndFeel(&boardLook_);
            k.onValueChange=[this,p]{
                using namespace armix::guitarfx;
                const auto i=boardIndex();if(refreshing_||i>=draft_.count||p>=pedalControlCount(draft_.blocks[i].module))return;
                draft_.blocks[i].values[p]=float(boardKnobs_[p].getValue());markCustom();dirty_=true;repaint(scaled82({1078,269,530,244}));
            };addChildComponent(k);
        }
    }
    void destroyDynamicBoard(){
        auto clear=[](juce::TextButton& b){b.onStateChange=nullptr;b.setLookAndFeel(nullptr);};
        clear(boardEdit_);clear(boardSwitch_);
        for(auto& b:boardActions_)clear(b);for(auto& b:boardRows_)clear(b);
        for(auto& b:boardChainHits_)clear(b);for(auto& b:boardChainPowers_)clear(b);
        for(auto& k:boardKnobs_)k.setLookAndFeel(nullptr);
    }
    static forge65::Rect boardActionRect(unsigned i)noexcept{
        return i<4?forge65::Rect{58.f+136.f*i,225,126,32}:forge65::Rect{1118.f+158.f*(i-4),225,148,32};
    }
    static forge65::Rect boardRowRect(unsigned i)noexcept{return {58.f+500.f*(i%2),271.f+34.f*(i/2),480,30};}
    static forge65::Rect boardKnobRect(unsigned i)noexcept{return {1164.f+156.f*i,329,62,62};}
    forge65::Rect chainCell(unsigned i)const noexcept{
        const float w=1472.f/float(std::max(2,int(draft_.count)));
        return {100.f+w*i,579,w,130};
    }
    forge65::Rect chainSelectRect(unsigned i)const noexcept{return chainCell(i).withHeight(96.f);}
    forge65::Rect chainPowerRect(unsigned i)const noexcept{return chainCell(i).withTrimmedTop(99.f).withSizeKeepingCentre(54.f,23.f);}
    void layoutDynamicBoard(){
        boardEdit_.setBounds(scaled82({790,548,200,28}));
        boardSwitch_.setBounds(scaled82({1238,460,200,34}));
        for(unsigned i=0;i<boardActions_.size();++i)boardActions_[i].setBounds(scaled82(boardActionRect(i)));
        for(unsigned i=0;i<boardRows_.size();++i)boardRows_[i].setBounds(scaled82(boardRowRect(i)));
        for(unsigned i=0;i<boardKnobs_.size();++i)boardKnobs_[i].setBounds(scaled82(boardKnobRect(i)));
        for(unsigned i=0;i<boardChainHits_.size();++i){boardChainHits_[i].setBounds(scaled82(chainSelectRect(i)));boardChainPowers_[i].setBounds(scaled82(chainPowerRect(i)));}
    }
    void refreshDynamicBoard(){
        using namespace armix::guitarfx;
        if(!usesPrecisionChrome())return;
        const bool chain=dynamicChain(),stage=dynamicBoardStage();
        const auto count=draft_.count>=2?unsigned(draft_.count-2):0u;
        if(boardIndex()==maxBlocks)boardSelectedId_=count?draft_.blocks[0].id:0;
        const auto i=boardIndex();const bool selected=i<draft_.count;
        boardEdit_.setVisible(true);boardEdit_.setEnabled(!stage||legacyRigLayout(draft_));
        boardEdit_.setButtonText(stage&&legacyRigLayout(draft_)?"BACK TO RIG":stage?"PEDALBOARD":"EDIT BOARD");
        for(unsigned a=0;a<boardActions_.size();++a){
            auto& b=boardActions_[a];b.setVisible(stage);
            b.setEnabled(a<4?draft_.count<maxBlocks:a==4?selected&&i>0:a==5?selected&&i+1<count:selected);
        }
        for(unsigned j=0;j<boardRows_.size();++j){
            auto& b=boardRows_[j];b.setVisible(stage&&j<count);
            if(j<count){b.setTitle(juce::String(blockName(draft_.blocks[j]))+" #"+juce::String(int(draft_.blocks[j].id)));b.setToggleState(j==i,juce::dontSendNotification);}
        }
        for(unsigned j=0;j<boardChainHits_.size();++j){
            const bool show=chain&&j<draft_.count;auto& b=boardChainHits_[j];auto& p=boardChainPowers_[j];b.setVisible(show);p.setVisible(show);
            if(show){b.setTitle(blockName(draft_.blocks[j]));p.setTitle(juce::String("Toggle ")+blockName(draft_.blocks[j]));p.setToggleState(acceptedEnabled(j),juce::dontSendNotification);}
        }
        boardSwitch_.setVisible(stage&&selected);
        if(selected){boardSwitch_.setToggleState(draft_.blocks[i].enabled,juce::dontSendNotification);boardSwitch_.setButtonText(pendingBlock(i)?"WAIT / ACK":draft_.blocks[i].enabled?"PEDAL ON":"PEDAL OFF");}
        for(unsigned p=0;p<boardKnobs_.size();++p){
            auto& k=boardKnobs_[p];const bool show=stage&&selected&&p<pedalControlCount(draft_.blocks[i].module);k.setVisible(show);
            if(show){const auto& b=draft_.blocks[i];k.setTitle(pedalControlName(b.module,p));k.setValue(b.values[p],juce::dontSendNotification);k.setDoubleClickReturnValue(true,pedalDefaults(b.module,b.id).values[p]);}
        }
    }
    static juce::String pedalValueText(const armix::guitarfx::Block& b,unsigned p){
        const float v=b.values[p];
        switch(b.module){
            case Module::gate:return p==0?juce::String(-80.f+50.f*v,1)+" dB":juce::String(p==1?120.f*v:12.f+228.f*v,1)+" ms";
            case Module::compressor:return p==0?juce::String(-36.f+30.f*v,1)+" dB":p==1?juce::String(1.5f+8.5f*v,1)+":1":juce::String(12.f*v,1)+" dB";
            case Module::tremolo:return p==0?juce::String(.5f+9.5f*v,2)+" Hz":juce::String(100.f*v,1)+"%";
            default:return juce::String(100.f*v,1)+"%";
        }
    }
    void paintBoardButton(juce::Graphics& g,const juce::TextButton& b,forge65::Rect rect){
        const bool enabled=b.isEnabled();const auto gold=juce::Colour(0xffedc58b);
        {juce::Graphics::ScopedSaveState save(g);g.setOpacity(enabled?1.f:.42f);forge65::image(g,b.getToggleState()?precision_.navOn:precision_.navOff,rect);}
        if(enabled&&(b.isOver()||b.isDown()||b.hasKeyboardFocus(true))){g.setColour(gold.withAlpha(b.isDown()?.16f:.08f));g.fillRoundedRectangle(rect.reduced(2.f),3.f);}
        forge82::text(g,b.getButtonText(),rect,13,enabled?gold:juce::Colour(0xff7e8889));
    }
    void paintBoardStage(juce::Graphics& g){
        using namespace armix::guitarfx;using forge82::text;using forge65::Rect;
        const auto gold=juce::Colour(0xffedc58b),ink=juce::Colour(0xffe2e4e2),muted=juce::Colour(0xffaeb5b6);
        const auto left=juce::Justification::centredLeft;
        const unsigned count=unsigned(draft_.count-2);const auto index=boardIndex();
        text(g,"PEDALBOARD / "+juce::String(int(count))+" OF 14",{60,189,248,30},15,gold,left);
        text(g,"INSERT BEFORE AMP",{348,189,250,30},12,muted,left);
        for(unsigned a=0;a<boardActions_.size();++a)paintBoardButton(g,boardActions_[a],boardActionRect(a));
        for(unsigned i=0;i<count;++i){
            const auto row=boardRowRect(i);const auto& b=draft_.blocks[i];const bool selected=i==index;
            g.setColour(juce::Colour(selected?0xff393025:boardRows_[i].isOver()?0xff252c2e:0xff101517));g.fillRoundedRectangle(row,3.f);
            if(selected){g.setColour(gold);g.fillRect(Rect{row.getX(),row.getY()+4.f,3.f,22.f});}
            text(g,juce::String(int(i+1)).paddedLeft('0',2),row.withWidth(42),12,muted);
            text(g,juce::String(blockName(b))+"  #"+juce::String(int(b.id)),row.withTrimmedLeft(45).withTrimmedRight(75),14,selected?gold:ink,left);
            text(g,pendingBlock(i)?"WAIT":acceptedEnabled(i)?"ON":"OFF",Rect{row.getRight()-70.f,row.getY(),70.f,row.getHeight()},12,pendingBlock(i)?gold:acceptedEnabled(i)?juce::Colour(0xff83c79f):muted);
        }
        if(count==0)text(g,"No pedals installed. Add a device above.",{60,280,990,50},16,muted,left);
        forge82::panel(g,{1078,269,530,244},juce::Colour(0xff252a2c));
        if(index>=draft_.count){text(g,"SELECT A PEDAL",{1093,285,500,40},16,muted);return;}
        const auto& b=draft_.blocks[index];
        text(g,juce::String(blockName(b))+" / BLOCK "+juce::String(int(b.id)),{1093,277,500,28},16,gold);
        for(unsigned p=0;p<pedalControlCount(b.module);++p){
            const auto k=boardKnobRect(p);const float x=k.getCentreX()-67.f;
            text(g,pedalControlName(b.module,p),{x,396,134,24},14,ink);
            text(g,pedalValueText(b,p),{x,423,134,22},14,gold);
        }
        paintBoardButton(g,boardSwitch_,{1238,460,200,34});
    }
    void paintDynamicChain(juce::Graphics& g,bool wet){
        using namespace armix::guitarfx;using forge82::text;using forge65::image;using forge65::Rect;
        const auto gold=juce::Colour(0xffedc58b),ink=juce::Colour(0xffe2e4e2),muted=juce::Colour(0xffaeb5b6);
        const auto selectedId=tab_==2?draft_.blocks[ampIndex(draft_)].id:tab_==3?draft_.blocks[cabIndex(draft_)].id:boardSelectedId_;
        for(unsigned i=0;i<draft_.count;++i){
            const auto& b=draft_.blocks[i];const auto cell=chainCell(i);const bool selected=b.id==selectedId;
            const float width=std::min(cell.getWidth()-8.f,140.f);
            const auto art=Rect{cell.getCentreX()-width*.5f,589,width,64};
            if(b.module==Module::amplifier)image(g,precision_.amp,art.withSizeKeepingCentre(width,std::min(64.f,width*.22f)));
            else if(b.module==Module::cabinet)image(g,forge_.body(3),art.withSizeKeepingCentre(width,std::min(64.f,width*.43f)));
            else if(b.module==Module::gate||b.module==Module::overdrive)image(g,forge_.body(b.module==Module::gate?0:1),art.withSizeKeepingCentre(42,56));
            else {const auto face=art.withSizeKeepingCentre(std::min(width,64.f),53);forge82::panel(g,face,juce::Colour(b.module==Module::compressor?0xff344c4c:0xff564332));text(g,b.module==Module::compressor?"COMP":"TREM",face,12,ink);}
            const auto shortName=b.module==Module::gate?"GATE":b.module==Module::overdrive?"DRIVE":b.module==Module::compressor?"COMP":b.module==Module::tremolo?"TREM":b.module==Module::amplifier?"AMP":"CAB";
            text(g,juce::String(int(i+1))+" "+shortName,cell.withY(654).withHeight(20),12,selected?gold:ink);
            const auto power=chainPowerRect(i);image(g,precision_.power,power);
            const bool pending=pendingBlock(i),enabled=acceptedEnabled(i);
            image(g,enabled&&wet?precision_.ledOn:precision_.ledOff,{power.getX()+5.f,power.getY()+7.f,9,9});
            if(pending){g.setColour(gold);g.fillEllipse(Rect{power.getX()+6.f,power.getY()+8.f,7,7});}
            text(g,pending?"WAIT":enabled?"ON":"OFF",power.withTrimmedLeft(15),10,pending||enabled?gold:muted);
            if(selected){g.setColour(gold);g.fillRoundedRectangle(Rect{cell.getX()+5.f,706,cell.getWidth()-10.f,2},1.f);}
            if(boardChainHits_[i].isOver()){g.setColour(gold.withAlpha(.08f));g.fillRoundedRectangle(chainSelectRect(i).reduced(3.f),3.f);}
        }
    }
