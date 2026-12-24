#pragma once
namespace MonthlyShop {
bool Install();
bool HandlePacket(const unsigned char* data,unsigned short length);
void BeforeNativePacket(unsigned short opcode);
void AfterShopOpen();
bool DrawPointCurrency(void* canvas,int x,int y);
}
