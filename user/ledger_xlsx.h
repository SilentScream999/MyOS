#pragma once
#include "ledger_styles.h"

namespace excel {
using namespace office;
constexpr int tabs=12;
struct SourceCell { unsigned start,end; int style; };
struct Page {
    Sheet data,original;
    SourceCell cells[ledger::count];
    Span rowTags[rows];
    char name[64],part[256],id[64];
    unsigned head,tail;
    bool changed;
};
struct Workbook {
    NativeBuffer<Page,tabs> pages;
    int size=0;
};
static Workbook books[2];
static int active=0,tab=0;
static Workbook& book(){return books[active];}
static NativeBuffer<Cell,32768> strings;
static int total=0;
static void reset(){styles->reset();book().size=0;tab=0;current->clear();}
static bool shared(Buffer* b){
    total=0;
    if(!b)return true;
    Reader r(*b);
    bool in=false,reading=false;unsigned used=0;
    while(r.next()){
        if(r.name.is("si")){
            if(!r.closing){
                if(total>=32768||(!strings.ensure((total/256+1)*256)))return false;
                in=true;used=0;strings[total][0]=0;
            }
            if(r.closing||r.empty){if(!in)return false;in=false;++total;}
        }else if(r.name.is("t"))reading=in&&!r.closing&&!r.empty;
        else if(r.content.n&&reading&&in&&!r.content.decode(strings[total],capacity,used))return false;
    }
    return r.ok;
}
static int cell_index(Span ref){
    if(ref.n<2||ref.p[0]<'A'||ref.p[0]>'Z')return -1;
    int row=Span{ref.p+1,ref.n-1}.integer(rows);
    return row<=0?-1:(row-1)*columns+ref.p[0]-'A';
}
static bool parse(Page& page,Buffer& b){
    for(auto& cell:page.cells)cell.style=-1;
    Reader r(b);
    bool inside=false,reading=false,formula=false;
    int i=-1;unsigned used=0;
    Span type{};
    while(r.next()){
        if(r.name.is("sheetData")){
            if(r.closing||r.empty){page.tail=r.pos;inside=false;}
            if(!r.closing){
                if(page.head||r.p[r.start+1]!='s')return false;
                page.head=r.start;inside=!r.empty;
            }
            continue;
        }
        if(!inside)continue;
        if(r.name.is("row")&&!r.closing&&!r.empty){
            int row=r.attr("r").integer(rows);
            if(row>0)page.rowTags[row-1]={r.p+r.start,r.pos-r.start};
        }
        if(r.name.is("c")){
            if(!r.closing){
                i=cell_index(r.attr("r"));
                if(i<0||page.cells[i].start)return false;
                auto& cell=page.cells[i];
                cell.start=r.start;cell.style=r.attr("s").integer(65535);
                page.data.styles[i]=cell.style<0?0:cell.style;
                type=r.attr("t");used=0;formula=reading=false;
            }
            if(r.empty||r.closing){
                if(i<0)return false;
                auto& value=page.data.cells[i];
                if(type.is("s")&&!formula){
                    int k=Span{value,used}.integer(total-1);
                    if(k<0)return false;
                    native_copy(value,capacity,strings[k]);
                }else if(type.is("b")&&!formula)native_copy(value,capacity,value[0]=='1'?"TRUE":"FALSE");
                page.cells[i].end=r.pos;i=-1;
            }
        }else if(i>=0){
            char* value=page.data.cells[i];
            if(r.name.is("f")){
                if(!r.closing){
                    if(r.empty||r.attr("t").is("shared")||r.attr("t").is("array"))return false;
                    used=1;value[0]='=';value[1]=0;formula=true;
                }
                reading=!r.closing;
            }else if(r.name.is("v")||r.name.is("t"))reading=!r.empty&&!r.closing&&!formula;
            else if(reading&&r.content.n&&!r.content.decode(value,capacity,used))return false;
        }
    }
    memcpy(&page.original,&page.data,sizeof(Sheet));
    return r.ok&&page.head&&page.tail>=page.head&&i<0;
}
static bool open(const char* name){
    if(!incoming->load(name))return false;
    auto* manifest=incoming->find("xl/workbook.xml");
    auto* rels=incoming->find("xl/_rels/workbook.xml.rels");
    if(!manifest||!rels||!shared(incoming->find("xl/sharedStrings.xml")))return false;
    Workbook& next=books[1-active];next.size=0;
    Reader r(*manifest);
    while(r.next())if(r.name.is("sheet")&&!r.closing){
        if(next.size==tabs||!next.pages.ensure(next.size+1))return false;
        Page& page=next.pages[next.size++];memset(&page,0,sizeof(page));
        unsigned len=0;
        if(!r.attr("name").decode(page.name,sizeof(page.name),len)||!len)return false;
        len=0;
        if(!r.attr("r:id").decode(page.id,sizeof(page.id),len)||!len)return false;
    }
    if(!r.ok||!next.size)return false;
    Reader links(*rels);
    while(links.next())if(links.name.is("Relationship")&&!links.closing){
        for(int k=0;k<next.size;++k){
            Page& page=next.pages[k];
            if(!links.attr("Id").is(page.id))continue;
            auto target=links.attr("Target");
            if(!target.n||links.attr("TargetMode").is("External"))return false;
            unsigned used=0;
            if(*target.p=='/'){++target.p;--target.n;}
            else {native_copy(page.part,256,"xl/");used=3;}
            if(!target.decode(page.part,256,used))return false;
        }
    }
    if(!links.ok)return false;
    for(int k=0;k<next.size;++k){
        Page& page=next.pages[k];
        for(int j=0;j<k;++j)if(tool_equal(next.pages[j].part,page.part))return false;
        Buffer* part=incoming->find(page.part);
        if(!part||!parse(page,*part))return false;
    }
    if(!loading->parse(incoming->find("xl/styles.xml")))return false;
    for(int k=0;k<next.size;++k)for(auto id:next.pages[k].data.styles)if(id>=loading->size)return false;
    auto old=styles;styles=loading;loading=old;
    accept();active=1-active;tab=0;
    memcpy(&sheet,&book().pages[0].data,sizeof(sheet));
    return true;
}
static void stash(){
    if(book().size)memcpy(&book().pages[tab].data,&sheet,sizeof(sheet));
}
static void select(int i){
    if(i==tab)return;
    stash();tab=i;
    memcpy(&sheet,&book().pages[i].data,sizeof(sheet));calc.reset(sheet);
}
static bool numeric(const char* s){
    if(*s=='-'||*s=='+')++s;
    if(s[0]=='0'&&s[1]>='0'&&s[1]<='9')return false;
    bool dot=false,digit=false;
    for(;*s;++s){
        if(*s=='.'&&!dot)dot=true;
        else if(*s>='0'&&*s<='9')digit=true;
        else return false;
    }
    return digit;
}
static void write_rows(Buffer& b,const Sheet& data,Page* page,Buffer* old){
    b.add("<sheetData>");
    for(int row=0;row<rows;++row){
        bool started=false;
        if(page&&page->rowTags[row].n){Span tag=page->rowTags[row];b.append(tag.p,tag.n);started=true;}
        for(int col=0;col<columns;++col){
            int i=row*columns+col;
            const char* value=data.cells[i];
            auto source=page?page->cells[i]:SourceCell{0,0,-1};
            int style=data.styles[i];
            bool sameValue=source.start&&tool_equal(page->original.cells[i],value);
            bool unchanged=sameValue&&page->original.styles[i]==style;
            if(!*value&&!unchanged&&!style&&source.style<0)continue;
            if(!started){b.add("<row r=\"");b.number(row+1);b.add("\">");started=true;}
            if(sameValue&&value[0]!='='){
                Span raw{old->data()+source.start,source.end-source.start};
                if(unchanged)b.append(raw.p,raw.n);
                else{
                    // Keep the original cell type, shared string and rich text runs.
                    Reader r(raw);
                    if(!r.next()){b.ok=false;return;}
                    b.add("<c");
                    for(unsigned k=0;k<r.attrs;++k)if(!r.keys[k].is("s"))copy_attr(b,r,k);
                    attribute(b,"s",style);b.add(r.empty?"/>":">");
                    b.append(raw.p+r.pos,raw.n-r.pos);
                }
                continue;
            }
            char ref[12];address(i,ref);
            b.add("<c r=\"");b.add(ref);b.add("\"");
            if(style||source.style>=0)attribute(b,"s",style);
            if(!value[0])b.add("/>");
            else if(value[0]=='='&&value[1]){
                b.add("><f>");b.xml(value+1,native_length(value+1));b.add("</f></c>");
            }else if(numeric(value)){
                b.add(" t=\"n\"><v>");b.add(value);b.add("</v></c>");
            }else{
                b.add(" t=\"inlineStr\"><is><t xml:space=\"preserve\">");
                b.xml(value,native_length(value));b.add("</t></is></c>");
            }
        }
        if(started)b.add("</row>");
    }
    b.add("</sheetData>");
}
static Buffer rebuilt[tabs];
static void prepare_new(){
        incoming->init(false);
        auto& manifest=incoming->add("xl/workbook.xml");
        manifest.add(declaration);
        manifest.add("<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
            "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
            "<sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets>"
            "<calcPr calcId=\"0\" fullCalcOnLoad=\"1\"/></workbook>");
        incoming->add("xl/_rels/workbook.xml.rels").add(
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
            "Target=\"worksheets/sheet1.xml\"/></Relationships>");
        auto& part=incoming->add("xl/worksheets/sheet1.xml");
        part.add(declaration);
        part.add("<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">");
        write_rows(part,sheet,nullptr,nullptr);
        part.add("</worksheet>");
}
static bool insert_before(Buffer& target,Buffer& src,const char* tag,const Buffer& addition){
    Reader r(src);
    while(r.next()){
        if(!r.closing||!r.name.is(tag))continue;
        target.clear();
        target.append(src.data(),r.start);
        target.append(addition.data(),addition.size);
        target.append(src.data()+r.start,src.size-r.start);
        return target.ok&&addition.ok;
    }
    return false;
}
static bool add_sheet(){
    Workbook& wb=book();
    if(wb.size>=tabs||current->count>=256)return false;
    if(!wb.size){
        prepare_new();
        if(!wb.pages.ensure(2))return false;
        auto& page=wb.pages[0];memset(&page,0,sizeof(page));
        native_copy(page.part,256,"xl/worksheets/sheet1.xml");
        native_copy(page.name,64,"Sheet1");
        if(!parse(page,*incoming->find(page.part)))return false;
        accept();wb.size=1;
    }
    if(!wb.pages.ensure(wb.size+1))return false;
    auto& page=wb.pages[wb.size];memset(&page,0,sizeof(page));
    auto& manifest=*current->find("xl/workbook.xml");
    auto& rels=*current->find("xl/_rels/workbook.xml.rels");
    auto& types=*current->find("[Content_Types].xml");
    int id=wb.size;
    Reader r(manifest);
    while(r.next())if(!r.closing&&r.name.is("sheet")){
        int item=r.attr("sheetId").integer(10000000);
        if(item<1)return false;
        if(item>id)id=item;
    }
    bool taken;
    do{
        ++id;taken=false;
        native_copy(page.name,64,"Sheet");native_number(id,page.name+5);
        native_copy(page.part,256,"xl/worksheets/sheet");native_number(id,page.part+19);
        native_copy(page.part+native_length(page.part),5,".xml");
        native_copy(page.id,64,"rLedger");native_number(id,page.id+7);
        for(int k=0;k<wb.size;++k)if(!NativeFileDialog::compare(wb.pages[k].name,page.name))taken=true;
        Reader list(rels);
        while(list.next())if(list.attr("Id").is(page.id))taken=true;
    }while(taken||current->find(page.part));
    static Buffer a,b,c,newpage;
    xml.clear();xml.add("<sheet xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" name=\"");
    xml.add(page.name);xml.add("\" sheetId=\"");xml.number(id);xml.add("\" r:id=\"");xml.add(page.id);xml.add("\"/>");
    if(!insert_before(a,manifest,"sheets",xml))return false;
    xml.clear();xml.add("<Relationship Id=\"");xml.add(page.id);
    xml.add("\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"");
    xml.add(page.part+3);xml.add("\"/>");
    if(!insert_before(b,rels,"Relationships",xml))return false;
    xml.clear();xml.add("<Override PartName=\"/");xml.add(page.part);
    xml.add("\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>");
    if(!insert_before(c,types,"Types",xml))return false;
    newpage.clear();
    newpage.add("<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData/></worksheet>");
    if(!newpage.ok||!parse(page,newpage))return false;
    swap_buffer(manifest,a);swap_buffer(rels,b);swap_buffer(types,c);
    swap_buffer(current->add(page.part),newpage);
    ++wb.size;select(wb.size-1);return true;
}

static bool save_styled(Package& pkg,const char* name){
    if(styles->size==styles->original)return pkg.save(name);
    static Buffer out,base,rels,types;
    auto source=pkg.find("xl/styles.xml");
    if(source){
        if(!render_styles(out,*source))return false;
        swap_buffer(out,*source);
        bool ok=pkg.save(name);
        swap_buffer(out,*source);return ok;
    }
    auto rel=pkg.find("xl/_rels/workbook.xml.rels"),type=pkg.find("[Content_Types].xml");
    if(!rel||!type||pkg.count>=256)return false;
    base.clear();base_styles(base);
    if(!base.ok||!render_styles(out,base))return false;
    xml.clear();xml.add("<Relationship Id=\"rLedgerStyles\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>");
    if(!insert_before(rels,*rel,"Relationships",xml))return false;
    xml.clear();xml.add("<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>");
    if(!insert_before(types,*type,"Types",xml))return false;
    auto& part=pkg.add("xl/styles.xml");
    swap_buffer(part,out);swap_buffer(*rel,rels);swap_buffer(*type,types);
    bool ok=pkg.save(name);
    swap_buffer(part,out);swap_buffer(*rel,rels);swap_buffer(*type,types);--pkg.count;
    return ok;
}
static bool save(const char* name){
    if(!book().size){
        prepare_new();return save_styled(*incoming,name);
    }
    stash();
    // Stage replacements separately so a failed write cannot invalidate row
    // spans, change an undo checkpoint or damage the original workbook.
    for(int k=0;k<book().size;++k){
        Page& page=book().pages[k];
        if(!page.changed)continue;
        auto* old=current->find(page.part);
        Buffer& b=rebuilt[k];b.clear();
        Reader r(*old);unsigned start=0;
        while(r.next()&&r.start<page.head){
            if(r.name.is("dimension")&&r.empty){
                b.append(old->data(),r.start);start=r.pos;
            }
        }
        b.append(old->data()+start,page.head-start);
        write_rows(b,page.data,&page,old);
        b.append(old->data()+page.tail,old->size-page.tail);
        if(!b.ok)return false;
    }
    auto exchange=[](){
        for(int k=0;k<book().size;++k){
            auto& page=book().pages[k];
            if(page.changed)swap_buffer(*current->find(page.part),rebuilt[k]);
        }
    };
    exchange();bool result=save_styled(*current,name);exchange();
    return result;
}
}
