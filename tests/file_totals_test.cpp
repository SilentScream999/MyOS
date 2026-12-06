#include <cstring>
#define NATIVE_HOST_TEST
#include "user/native_file_totals.h"
#include "native_tools_fs.h"
static NativeFileTotals totals;
static void finish(){for(unsigned i=0;totals.active&&i<100000;++i)totals.step(7);assert(!totals.active);}
int main(){
    folders.insert("/home/tree");folders.insert("/home/tree/empty");folders.insert("/home/tree/nested");
    files["/home/tree/.hidden"]={"hidden"};files["/home/tree/nested/note"]={"note"};files["/home/outside"]={"outside"};
    for(unsigned i=0;i<700;++i)files["/home/tree/file-"+std::to_string(i)]={"XX"};
    assert(totals.add("/home/tree")&&totals.add("/home/tree/nested/note")&&totals.root_count==1);
    totals.begin();totals.step(1);assert(totals.active&&totals.files==0);finish();
    assert(totals.files==702&&totals.bytes==1410&&totals.folders==2&&!totals.skipped);
    // Reverse selection order also collapses a selected ancestor/descendant.
    totals.reset();assert(totals.add("/home/tree/nested/note")&&totals.add("/home/tree")&&totals.add("/home/outside"));
    assert(totals.root_count==2);totals.begin();finish();assert(totals.files==703&&totals.bytes==1417);
    totals.reset();assert(totals.add("/home/tree"));totals.begin();totals.step(5);totals.cancel();
    auto partial=totals.files;totals.step();assert(totals.cancelled&&!totals.active&&totals.files==partial);
    totals.begin();totals.step(5);++mock_generation;totals.step();assert(totals.storage_changed&&!totals.active);
    unreadable.insert("/home/tree/nested");totals.begin();finish();assert(totals.skipped==1&&totals.files==701&&totals.bytes==1406);unreadable.clear();
    // Invalid/missing roots are reported as partial, with no filesystem writes.
    totals.reset();assert(totals.add("/missing"));totals.begin();finish();assert(totals.skipped==1&&!totals.files);
    files["/home/large-a"]={"A"};files["/home/large-b"]={"B"};reported_sizes["/home/large-a"]=UINT64_MAX-1;reported_sizes["/home/large-b"]=3;
    totals.reset();assert(totals.add("/home/large-a")&&totals.add("/home/large-b"));totals.begin();finish();assert(totals.overflow&&totals.files==1);
    assert(writes==0&&descriptors.empty());
    puts("PASS: recursive totals beyond 512 rows, hidden/empty entries, overlap, bounded steps, cancellation, storage changes, errors and overflow");
}
