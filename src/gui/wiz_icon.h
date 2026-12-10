#ifndef WYZAR_WIZ_ICON_H
#define WYZAR_WIZ_ICON_H

// The Explorer package icon uses five polygons on a 32-unit canvas.
template<class Point,class Draw>
static void wiz_icon_layers(Draw draw) {
    static constexpr Point brim[]={{2,23},{7,20},{23,19},{30,23},{28,26},{19,28},{8,27}};
    static constexpr Point crown[]={{7,21},{12,9},{18,3},{25,4},{20,8},{24,21},{17,24}};
    static constexpr Point light[]={{12,10},{18,3},{22,4},{17,9},{13,21},{8,21}};
    static constexpr Point band[]={{8,18},{22,17},{24,21},{17,24},{7,21}};
    static constexpr Point star[]={{26,7},{27,10},{30,11},{27,12},{26,15},{25,12},{22,11},{25,10}};
    draw(brim,0xff7b65bb);
    draw(crown,0xff9a82db);
    draw(light,0xffbba4f4);
    draw(band,0xffedc985);
    draw(star,0xffffdf9b);
}

#endif
