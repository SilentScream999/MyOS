#pragma once
struct Range {
    int start,width,height;
    bool contains(int i)const{
        int x=i%columns-start%columns,y=i/columns-start/columns;
        return x>=0&&x<width&&y>=0&&y<height;
    }
};
static Range selection(){
    int end=range_end<0?selected:range_end;
    int x=selected%columns,y=selected/columns,right=end%columns,bottom=end/columns;
    if(x>right){int t=x;x=right;right=t;}
    if(y>bottom){int t=y;y=bottom;bottom=t;}
    return {y*columns+x,right-x+1,bottom-y+1};
}
static void clear_range(){
    Range r=selection();
    apply_cells(r.start,r.width,r.height,nullptr,"");
}
static char clipboard[65537];
static void copy_range(bool cut){
    auto r=selection();unsigned used=0;
    for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){
        const char* s=sheet.cells[r.start+y*columns+x];
        unsigned len=native_length(s);
        if(used+len+(x||y)>65536){note("Selection exceeds the clipboard limit.");return;}
        if(x||y)clipboard[used++]=x?'\t':'\n';
        memcpy(clipboard+used,s,len);used+=len;
    }
    if(!native_clipboard_set(clipboard,used)){note("Copy failed.");return;}
    if(cut)clear_range();else note("Copied selection.");
}
static bool paste_range(const char* data,unsigned n){
    if(!n)return false;
    int start=selection().start,width=0,x=0,y=0;
    for(unsigned at=0;at<=n;){
        if(start/columns+y>=rows||start%columns+x>=columns)return false;
        unsigned first=at;
        while(at<n&&data[at]!='\t'&&data[at]!='\r'&&data[at]!='\n'){
            if(data[at]<32||data[at]>126||at-first>=capacity-1)return false;
            ++at;
        }
        char* value=spare.cells[y*columns+x];
        memcpy(value,data+first,at-first);value[at-first]=0;++x;
        if(at<n&&data[at]=='\t'){++at;continue;}
        if(!width)width=x;
        if(width!=x)return false;
        ++y;x=0;
        if(at==n)break;
        if(data[at++]=='\r'&&at<n&&data[at]=='\n')++at;
        if(at==n)break;
    }
    if(!apply_cells(start,width,y,&spare))return false;
    selected=start;range_end=start+(y-1)*columns+width-1;reveal();
    return true;
}
static void auto_sum(){
    auto r=selection();
    int end=r.start+(r.height-1)*columns+r.width-1;
    if(r.width*r.height>1){
        if(end/columns==rows-1){note("No space below the selection.");return;}
        selected=end+columns;
    }else{
        if(selected<columns){note("Select a range or a cell below the numbers.");return;}
        r.start=selected%columns;end=selected-columns;
    }
    begin();native_copy(draft,capacity,"=SUM(");
    address(r.start,draft+5);
    unsigned n=native_length(draft);draft[n++]=':';
    address(end,draft+n);
    native_copy(draft+native_length(draft),2,")");
    input.position=input.anchor=native_length(draft);
    note("Press Enter to confirm the total or Esc to cancel.");
}
