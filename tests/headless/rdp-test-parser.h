/* Headless test-only RDP stream framing; lengths match parallel_imp.cpp. */
static unsigned test_rdp_words[65536],test_rdp_count;
/* Match the normal video plugin's FullSync interrupt delay calculation. */
static unsigned test_rdp_clock(unsigned hs,unsigned xs,unsigned width,unsigned vs,unsigned ys) {
    unsigned h0=(hs>>16)&1023,h1=hs&1023,v0=(vs>>16)&1023,v1=vs&1023;
    unsigned hd=h0>h1?h0-h1:h1-h0,vd=v0>v1?v0-v1:v1-v0;
    if(!hd)hd=width;
    unsigned w=xs ? hd*(xs&4095)/1024 : 320;
    unsigned h=ys ? vd*(ys&4095)/2048 : 240;
    return w*h*2;
}
static int test_rdp_consume(unsigned first,unsigned second) {
    static const unsigned char length[64]={
        1,1,1,1,1,1,1,1,4,6,12,14,12,14,20,22,
        1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
        1,1,1,1,2,2,1,1,1,1,1,1,1,1,1,1,
        1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
    test_rdp_words[test_rdp_count++]=first;
    test_rdp_words[test_rdp_count++]=second;
    unsigned op=(test_rdp_words[0]>>24)&63;
    if(test_rdp_count<length[op]*2)return 0;
    test_rdp_count=0;
    return op==0x29;
}
