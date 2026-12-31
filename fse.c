/* xo */
/* fse.c (file search engine) fixed font */
#include "headall.h"
#include "fse.h"
void clear_cache(){
memset(cache, 0, sizeof(cache));
next_id = 1;
}
int load_cache(){
struct flock fl = {0};
FILE* fp = fopen(CACHE_PATH, "rb");
unsigned int saved_next, count;
saved_next = count = 0;
clear_cache();
fl.l_type = F_RDLCK;
fl.l_whence = SEEK_SET;
fl.l_start = 0;
fl.l_len = 0;
fcntl(fp, F_SETLKW, &fl);
if (fread(&saved_next, sizeof(saved_next), 1, fp) != 1 || // read
fread(&count, sizeof(count), 1, fp) != 1) {
fprintf(stderr, "different.\n");
fl.l_type = F_UNLCK;
fcntl(fp, F_SETLK, &fl);
fclose(fp);
return 0;
}
int k = 0;
for (unsigned int n = 0; n < count && k < MAX_CACHE; n++) {
int id, layers;
unsigned int len;
if (fread(&id, sizeof(int), 1, fp) != 1) break;
if (fread(&layers, sizeof(int), 1, fp) != 1) break;
if (fread(&len, sizeof(unsigned int), 1, fp) != 1) break;
if (len == 0 || len > SSS_len) break;
if (fread(cache[k].str, 1, len, fp) != len) break;
cache[k].str[len - 1] = '\0';
cache[k].cache_id = id;
cache[k].layers   = layers;
if ((unsigned int)id >= next_id) next_id = (unsigned int)id + 1; // inc1
k++;
}
fl.l_type = F_UNLCK;
fcntl(fp, F_SETLK, &fl);
fclose(fp);

if (saved_next > next_id) next_id = saved_next; // p
return k;
}
void save_cache(){
FILE* fp = fopen(CACHE_PATH, "wb");
unsigned int count = 0;
struct flock fl = {0};
fl.l_type = F_WRLCK;
fl.l_whence = SEEK_SET;
fl.l_start = 0;
fl.l_len = 0;
fcntl(fp, F_SETLKW, &fl);
for (int i = 0; i < MAX_CACHE; i++)
if (cache[i].cache_id != 0) count++;
fwrite(&next_id, sizeof(next_id), 1, fp);
fwrite(&count,   sizeof(count),   1, fp);
for (int i = 0; i < MAX_CACHE; i++) {
if (cache[i].cache_id == 0) continue;
unsigned int len = (unsigned int)strlen(cache[i].str) + 1;
fwrite(&cache[i].cache_id, sizeof(int), 1, fp);
fwrite(&cache[i].layers,   sizeof(int), 1, fp);
fwrite(&len, sizeof(unsigned int), 1, fp);
fwrite(cache[i].str, 1, len, fp);
}
fl.l_type = F_UNLCK;
fcntl(fp, F_SETLK, &fl);
fclose(fp);
return 0;
}
int addtem(char* str, int layers){
for (int i = 0; i < MAX_CACHE; i++) {
if (cache[i].cache_id == 0) {
snprintf(cache[i].str, SSS_len, "%s", str);
cache[i].layers   = layers;
cache[i].cache_id = (int)next_id++;
return cache[i].cache_id;
}}
return -1;
}
void gettem(int id, char* str){
char str1[128];
for (int i = 0; i < MAX_CACHE; i++) {
if (cache[i].cache_id == id) {
  sprintf(str1, "%d \"%s\" %d", cache[i].cache_id,
      cache[i].str, cache[i].layers);
  strcpy(str, str1);
} } }
void dele(int id){
for (int i = 0; i < MAX_CACHE; i++) {
if (cache[i].cache_id == id) {
memset(&cache[i], 0, sizeof(typestruct));
} } }
int printftp(){
int count = 0;
for (int i = 0; i < MAX_CACHE; i++) {
if (cache[i].cache_id == 0) continue;
printf("[%d] cache_id: %d / str: %s / layers: %d\n",
       count + 1, cache[i].cache_id, cache[i].str, cache[i].layers);
count++;
} }
/* EOC EOT EOF i18n */
