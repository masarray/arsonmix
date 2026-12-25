// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/audio_editor/EditorService.h"
#include <cassert>
#include <iostream>
using namespace armix::editor;
int main(){
    using namespace std::chrono_literals;
    const auto unique=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root=fs::temp_directory_path()/("arson-record-owner-test-"+unique);
    assert(fs::create_directory(root));
    auto wait=[](auto predicate){
        const auto end=std::chrono::steady_clock::now()+5s;
        while(std::chrono::steady_clock::now()<end){if(predicate())return true;std::this_thread::sleep_for(5ms);}
        return false;
    };
    {
        RecorderService recorder;PreviewTransport preview;
        EditorService editor(recorder,preview,root/"auto",48000);
        assert(wait([&]{return bool(editor.view());}));
        auto v=editor.existingRecordState();
        assert(!v.configured&&!editor.recordExisting(v.viewSequence,v.intentSerial));
        assert(!fs::exists(root/"auto")); // remote cannot auto-create
        EditorCommand create;create.op=EditorOp::create;create.id=1;create.path=root/"project";
        assert(editor.submit(create));
        assert(wait([&]{return editor.existingRecordState().configured;}));
        v=editor.existingRecordState();
        assert(!editor.recordExisting(v.viewSequence+1,v.intentSerial)); // stale accepted view
        assert(!editor.recordExisting(v.viewSequence,v.intentSerial+1)); // stale local owner
        const auto id=editor.recordExisting(v.viewSequence,v.intentSerial);assert(id);
        assert(wait([&]{auto s=editor.existingRecordState();return s.recorder.session&&s.recorder.desired==CaptureIntent::record;}));
        assert(editor.existingRecordState().recorder.phase!=CapturePhase::recording); // no PCM provided
        assert(editor.cancelExisting(id)); // remote revoke seals/stops exact action
        assert(wait([&]{auto s=editor.existingRecordState();return s.recorder.desired==CaptureIntent::stopped&&s.recorder.phase==CapturePhase::ready;}));
        v=editor.existingRecordState();const auto second=editor.recordExisting(v.viewSequence,v.intentSerial);assert(second);
        editor.record(); // local owner deliberately takes over
        assert(!editor.cancelExisting(second));
        editor.stopCapture();
        assert(wait([&]{return editor.existingRecordState().recorder.desired==CaptureIntent::stopped;}));
    }
    fs::remove_all(root);
    std::cout<<"ARSONLINK_EXISTING_RECORD_OWNER_PIN_LOCAL_PRIORITY_PASS\n";
}
