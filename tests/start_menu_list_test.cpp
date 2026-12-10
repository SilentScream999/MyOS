#include <cassert>
#include <initializer_list>
#include "../src/gui/start_menu_list.h"

int main(){
    // Each app remains reachable and maps to its original catalog index at
    // common display heights, including the last partially filled page.
    for(int count:{0,1,16,17,153,4096})for(int rows:{1,8,13,16,24}){
        StartMenuList list{count,rows,0};
        for(int i=0;i<count;++i){
            list.first=list.scrolled(1);
            assert(list.clamped()>=0&&list.clamped()<=list.limit());
        }
        assert(list.clamped()==list.limit());
        if(count)assert(list.item((count<rows?count:rows)-1)==count-1);
        assert(list.item(-1)==-1&&list.item(rows)==-1);
        list.first=list.scrolled(-count);
        assert(list.clamped()==0);
        for(int first=0;first<=list.limit();first+=rows){
            list.first=first;
            for(int row=0;row<rows;++row)
                assert(list.item(row)==(first+row<count?first+row:-1));
        }
        list.first=count+100;assert(list.clamped()==list.limit());
        list.first=-100;assert(list.clamped()==0);
    }
}
