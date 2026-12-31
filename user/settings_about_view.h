// Compact down to Settings' 720x560 minimum; additional height adds spacing.
static NativeDialogRect about_button(const SettingsLayout& l,int n){
    int y=surface.h-46,gap=8,w=(l.width-2*gap)/3;
    return {l.left+n*(w+gap),y,n==2?l.width-2*(w+gap):w,30};
}
static int about_hit(const SettingsLayout& l,int x,int y){
    for(int i=0;i<3;++i)if(about_button(l,i).contains(x,y))return 60+i;
    return -1;
}
static void about_row(NativeDialogRect card,int y,AboutField field){
    int left=card.x+14,value=card.x+card.w/3+18;
    char text[128];about_value(field,text,sizeof(text));
    int font=surface.w>=840?14:12;
    surface.text(left,y,about_labels[field],muted,value-8,font);
    surface.text(value,y,text,ink,card.x+card.w-12,font);
}
static void settings_draw_about(const SettingsLayout& l){
    NativeDialogRect hero={l.left,98,l.width,82};
    settings_card(hero);surface.wizard(hero.x+16,hero.y+12,54);
    surface.text(hero.x+82,hero.y+10,"WyzarOS",ink,hero.x+hero.w-12,24);
    surface.text(hero.x+82,hero.y+38,"Development channel  |  x86-64",0xffd0b7eb,hero.x+hero.w-12,12);
    char build[92];about_build_line(build,sizeof(build));
    surface.text(hero.x+82,hero.y+57,build,muted,hero.x+hero.w-12,12);
    int row=surface.h>=650?25:20;
    NativeDialogRect hardware={l.left,190,l.width,37+6*row};
    settings_card(hardware);surface.text(hardware.x+14,hardware.y+10,"Device specifications",ink,0,16);
    for(int i=0;i<6;++i)about_row(hardware,hardware.y+33+i*row,(AboutField)i);
    NativeDialogRect system={l.left,hardware.y+hardware.h+10,l.width,34+3*row};
    settings_card(system);surface.text(system.x+14,system.y+10,"System details",ink,0,16);
    for(int i=6;i<9;++i)about_row(system,system.y+31+(i-6)*row,(AboutField)i);
    surface.text(l.left,surface.h-66,about_note[0]?about_note:"An independent desktop OS in development.",muted,l.left+l.width,12);
    const char* names[]={"Copy information","Notices","GitHub"};
    for(int i=0;i<3;++i)settings_button(about_button(l,i),names[i],true,i==0,about_focus==i,hovered==60+i);
}
