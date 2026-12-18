#include "tokens.h"
#include <libxml/HTMLparser.h>

// Only caller-supplied bytes enter the parser. No filesystem or network fetches.
static xmlParserErrors deny(void* ctx,const char* url,const char* id,xmlResourceType type,
                            xmlParserInputFlags flags,xmlParserInput** out){
    *out=NULL;
    return XML_IO_EACCES;
}
static void start(void* data,const xmlChar* name,const xmlChar** attrs){
    struct ReaderSink* sink=data;
    const char *href=NULL,*alt=NULL;
    for(;attrs&&*attrs;attrs+=2){
        if(xmlStrEqual(attrs[0],BAD_CAST "href"))href=(const char*)attrs[1];
        if(xmlStrEqual(attrs[0],BAD_CAST "alt"))alt=(const char*)attrs[1];
    }
    sink->tag(sink->page,(const char*)name,href,alt,0);
}
static void end(void* data,const xmlChar* name){
    struct ReaderSink* sink=data;
    sink->tag(sink->page,(const char*)name,NULL,NULL,1);
}
static void chars(void* data,const xmlChar* text,int size){
    struct ReaderSink* sink=data;
    sink->text(sink->page,(const char*)text,size);
}
int reader_parse(const char* html,int length,struct ReaderSink* sink){
    htmlSAXHandler sax={0};
    sax.startElement=start;
    sax.endElement=end;
    sax.characters=chars;
    htmlParserCtxt* ctx=htmlNewSAXParserCtxt(&sax,sink);
    if(!ctx)return 0;
    xmlCtxtSetResourceLoader(ctx,deny,NULL);
    int options=HTML_PARSE_HTML5|HTML_PARSE_NOERROR|HTML_PARSE_NOWARNING|HTML_PARSE_NODEFDTD|HTML_PARSE_IGNORE_ENC;
    htmlDocPtr doc=htmlCtxtReadMemory(ctx,html,length,NULL,"UTF-8",options);
    int ok=xmlCtxtGetStatus(ctx)&XML_STATUS_CATASTROPHIC_ERROR?0:1;
    if(doc)xmlFreeDoc(doc);
    htmlFreeParserCtxt(ctx);
    return ok;
}
