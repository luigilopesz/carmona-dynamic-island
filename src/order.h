// A stable sort in a fraction of the code the library's sorts bring.
#pragma once
#include <algorithm>

// ponytail: insertion sort, n^2 moves for a list in reverse; for lists that are short or arrive nearly in order.
template <class V, class Less>
void stableSort(V& v, Less less) {
    for (auto i = v.begin(); i != v.end(); ++i) std::rotate(std::upper_bound(v.begin(), i, *i, less), i, i + 1);
}
