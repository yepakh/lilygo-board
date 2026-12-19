#include <stdlib.h>
#include <string.h>
static char *strsep(char **p, const char *delim) { if (!*p) return NULL; char *s=*p, *end=strpbrk(s,delim); if(end){*end=0;*p=end+1;}else *p=NULL; return s; }
