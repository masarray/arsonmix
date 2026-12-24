// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/remote/RemoteDlmsControl.h"
#include <cassert>
#include <iostream>
using namespace armix::remote;
int main(){
    // Model the actual synchronous CONTROL owner with an accepted revision
    // and independent device/route state. No audio or device is generated.
    DlmsView accepted{42,77,0,true,{{1,0,0,0.,2.5,-1.,true},{2,0,1,-3.,0.,-6.,true}}};
    const auto snapshot=decodeDlmsView(encodeDlmsView(accepted));
    assert(snapshot&&*snapshot==accepted);
    assert(!decodeDlmsView(encodeDlmsView(accepted)+"\t"));
    assert(!decodeDlmsView("DLMS_STATE\t42\t77\t0\t1\t1\t1\t0\t0\tNaN\t0\t0\t1"));
    DlmsGateway gateway;int writes=0;bool falseSuccess=false,changeOther=false;
    gateway.bind([&]{return std::optional<DlmsView>(accepted);},[&](const DlmsRequest& q){
        ++writes;if(falseSuccess)return true;
        auto& row=accepted.rows.at(q.token-1);
        switch(q.field){case DlmsField::gain:row.gainDb=q.value;break;
            case DlmsField::delay:row.delayMs=q.value;break;
            case DlmsField::ceiling:row.ceilingDbfs=q.value;break;}
        if(changeOther)accepted.rows[0].limiterEnabled=false;
        ++accepted.revision;return true;
    });
    const DlmsRequest gain{1,42,77,0,2,DlmsField::gain,-12.3};
    const auto edit=decodeDlmsRequest(encodeDlmsRequest(gain));assert(edit);
    auto receipt=gateway.apply(*edit,42);assert(receipt.accepted&&receipt.revision==1&&writes==1);
    assert(decodeDlmsAck(encodeDlmsAck(receipt))->accepted);
    assert(accepted.rows[0].gainDb==0.&&accepted.rows[1].gainDb==-12.3);
    assert(!gateway.apply(*edit,42).accepted&&writes==1);
    assert(!gateway.apply({2,42,78,1,2,DlmsField::delay,3.},42).accepted&&writes==1);
    assert(!gateway.apply({2,42,77,1,3,DlmsField::delay,3.},42).accepted&&writes==1);
    assert(!gateway.apply({2,42,77,1,2,DlmsField::ceiling,0.1},42).accepted&&writes==1);
    assert(!decodeDlmsRequest("DLMS_SET\t2\t42\t77\t1\t2\t3\t1"));
    assert(!decodeDlmsRequest("DLMS_SET\t2\t42\t77\t1\t2\t2\t-1\t"));
    falseSuccess=true;assert(!gateway.apply({2,42,77,1,1,DlmsField::delay,4.},42).accepted&&writes==2);
    falseSuccess=false;changeOther=true;assert(!gateway.apply({3,42,77,1,2,DlmsField::delay,4.},42).accepted&&writes==3);
    changeOther=false;accepted.editable=false;
    assert(!gateway.apply({4,42,77,2,2,DlmsField::delay,6.},42).accepted&&writes==3);
    assert(!gateway.state(43));assert(gateway.state(42)&&!gateway.state(42)->editable);
    std::cout<<"ARSONLINK_DLMS_TYPED_ACCEPTED_SETTINGS_PASS\n";
}
