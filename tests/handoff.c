#include "../ui/main.c"
#include <assert.h>
int main(void) {
    J *ink=json_tokener_parse("[[{\"tool\":3},0.1,0.25,0.8,0.5],[{\"tool\":7,\"note\":\"private\"},0.3,0.4]]");
    J *packet=portable_lines(ink,FALSE);
    assert(packet && len(packet)==1 && !strcmp(encode(packet),"[[true,1000,2500,8000,5000]]"));
    J *roundtrip=portable_lines(packet,TRUE);
    assert(len(roundtrip)==1 && attr(at(roundtrip,0),"tool",0)==MARK);
    assert(coord(at(roundtrip,0),1)==.1);
    json_object_array_put_idx(at(packet,0),1,json_object_new_int(10001));
    assert(!portable_lines(packet,TRUE));
    json_object_put(ink);
    json_object_put(packet);
    json_object_put(roundtrip);
}
