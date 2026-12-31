/* testbed.c */
#include "headall.h"
#include "strtoo.c"
#include "fse.c"
#include "take.c"
#include "fse.h"
int main(void){
char str1[128], str2[128], str3[128], str5[128];
char str4[128], str6[128], arg2[12],   arg3[32];
int arg1;
// rm -rf ./cache_mem; touch cache_mem
int loaded = load_cache();
//    printf("loaded: %d items, next_id: %u\n", loaded, next_id);
int id[6];
PaCK_L3(str1, BG, "a.bmp", "graph1");
UNPaCK_L3(str1, arg1, arg2, arg3);
id[1] = addtem(str1, 3);
PaCK_L3(str2, BG, "b.bmp", "graph2");
UNPaCK_L3(str2, arg1, arg2, arg3);
id[2] = addtem(str2, 3);
PaCK_L3(str3, BG, "c.bmp", "graph3");
UNPaCK_L3(str3, arg1, arg2, arg3);
id[3] = addtem(str3, 3);
PaCK_L3(str4, BG, "d.bmp", "graph4");
UNPaCK_L3(str4, arg1, arg2, arg3);
id[4] = addtem(str4, 3);
PaCK_L3(str5, BG, "e.bmp", "graph5");
UNPaCK_L3(str5, arg1, arg2, arg3);
id[5] = addtem(str5, 3);
PaCK_L3(str6, BG, "f.bmp", "graph6");
UNPaCK_L3(str6, arg1, arg2, arg3);
id[6] = addtem(str6, 3);
/*PaCK_L2(str2, WINDOW, "10,10,300,304", "test window");
UNPaCK_L2(str2, arg1, arg2, arg3);
id[2] = addtem(str2, 2);
PaCK_L1(str3, BTN, "100,100,70,50", "ok button1");
UNPaCK_L1(str3, arg1, arg2, arg3);
id[3] = addtem(str3, 1);*/
//gettem(9, (char *)str4);
//printf("-----[9]-----------%s------------\n",str4);
save_cache();
printftp();
//del_item(2);
// snapshot_take(2);
//system("./startcc");
// snapshot_take(3);
}
/* EOF EOC EOT */
