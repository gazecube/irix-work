#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <X11/Intrinsic.h>
#include <Xm/Xm.h>
#include "XmI.h"
extern _XmString _XmStringCreate(XmString);
extern Boolean _XmStringEmpty(_XmString);
int main(int argc,char **argv) {
 XtAppContext app;int i; const char *texts[]={"Hello","", "Some native text"};
 XtAppInitialize(&app,"Strings",NULL,0,&argc,argv,NULL,NULL,0);
 for(i=0;i<3;i++) {
  XmString e=XmStringCreateSimple((char*)texts[i]);
  _XmString v=_XmStringCreate(e);_XmStringOpt p=(_XmStringOpt)v;
  printf("case=%d opt=%u length=%u width=%u empty=%u\n",i,p->optimized,p->char_count,p->pixel_width,_XmStringEmpty(v));fflush(stdout);
  assert(p->optimized==1);assert(p->char_count==strlen(texts[i]));
  assert(!memcmp(p->text,texts[i],strlen(texts[i])));
  assert(!!_XmStringEmpty(v)==!texts[i][0]);
 }
 puts("PASS: native fields, text, and empty/nonempty dispatch");return 0;
}
