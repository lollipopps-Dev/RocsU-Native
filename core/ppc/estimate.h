// The Wii U's rough "1/x" and "1/sqrt(x)", bit for bit. Tables from Cemu; see estimate.cpp.
#pragma once
namespace rocsu {
double fres_espresso(double x);
double frsqrte_espresso(double x);
}
