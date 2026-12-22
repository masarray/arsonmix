// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/device/AsioStartupPolicy.h"
#include <array>
#include <cstdlib>
#include <string_view>

int main()
{
    using P=armix::device::AsioStartupPolicy;
    constexpr std::array<std::string_view,1> i={"Pro Interface"};
    constexpr std::array<std::string_view,1> o={"Pro Interface"};
    constexpr std::array<std::string_view,1> none={""};
    constexpr std::array<std::string_view,1> other={"ASIO4ALL"};
    constexpr std::array<std::string_view,2> multiple={"Pro Interface","ASIO4ALL"};
    const std::array<std::string_view,0> empty={};
    if(P::preferAsio(i,o)||!P::preferAsio(i,o,true))std::abort();
    if(P::preferAsio(other,other,true))std::abort();
    if(!P::isAggregateName(std::wstring_view(L" ASIO4ALL v2"))||
       !P::isAggregateName(std::string_view("asio4all"))||
       P::isAggregateName(std::string_view("Any physical interface")))std::abort();
    if(P::preferAsio(i,other,true))std::abort();
    if(P::preferAsio(i,multiple,true))std::abort();
    if(P::preferAsio(multiple,i,true))std::abort();
    if(P::preferAsio(empty,o,true))std::abort();
    if(P::preferAsio(i,empty,true))std::abort();
    if(P::preferAsio(none,none,true))std::abort();
    return 0;
}
