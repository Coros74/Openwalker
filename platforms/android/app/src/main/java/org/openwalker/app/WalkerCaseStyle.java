package org.openwalker.app;

/** Local shell preferences, independent of the LCD artwork and walk profile. */
enum WalkerCaseStyle {
    POKE("poke", "Poké Ball", 0xffbf293b, 0xff981d2e, 0xffed626b),
    GREAT("great", "Great Ball", 0xff3157a5, 0xff23397f, 0xffdc444c),
    ULTRA("ultra", "Ultra Ball", 0xff333943, 0xff232730, 0xffecbd44),
    MASTER("master", "Master Ball", 0xff7849a8, 0xff53347e, 0xffd666ac);

    final String id, label;
    final int upper, upperEdge, marking;

    WalkerCaseStyle(String id, String label, int upper, int upperEdge, int marking) {
        this.id=id; this.label=label; this.upper=upper; this.upperEdge=upperEdge; this.marking=marking;
    }

    static WalkerCaseStyle fromId(String id) {
        for(WalkerCaseStyle style:values()) if(style.id.equals(id))return style;
        return POKE;
    }
}
