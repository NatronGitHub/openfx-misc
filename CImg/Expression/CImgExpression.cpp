/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2021 The Natron Developers
 * (C) 2013-2018 INRIA
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * OFX CImgExpression plugin.
 */

#include <memory>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>
#include <stdio.h> // for snprintf & _snprintf
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#  include <windows.h>
#  if defined(_MSC_VER) && _MSC_VER < 1900
#    define snprintf _snprintf
#  endif
#endif // defined(_WIN32) || defined(__WIN32__) || defined(WIN32)

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h"

#include "CImgFilter.h"
#include "CImgFFTConvolve.h" // cimgFFTLoad(): the math parser's fft() uses FFTW with FFT=fftw3

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "G'MIC Expression"
#define kPluginGrouping      "Filter"
#define kPluginDescription \
    "Quickly generate or process image from mathematical formula evaluated for each pixel.\n" \
    "Full documentation for G'MIC/CImg expressions can be found at http://gmic.eu/reference.shtml#section9\n" \
    "The only difference is the predefined variables 'T' (current time), 'K' (render scale), and 'X' and 'Y' (pixel coordinates in the full-size image).\n" \
    "'x' and 'y' are the column and row of the processed buffer: they start at 0 at the lower-left corner of the processed region (the render window within the region of definition), and are at the render scale. 'X' and 'Y' are the coordinates of the same pixel in the full-size image, the same at any render scale and wherever the processed region starts: X=(x+x1+0.5)/K-0.5, where x1 is the left of the buffer, in pixels at the render scale (pixel centres map to pixel centres). An expression that assigns X or Y (X=..., const X=...) keeps its own.\n" \
    "\n" \
    "Sample expressions:\n" \
    "\n" \
    "'j(sin(y/100/k+t/10)*20*k,sin(x/100/k+t/10)*20*k)' distorts the image with time-varying waves.\n" \
    "\n" \
    "'0.5*(j(1)-j(-1))' will estimate the X-derivative of an image with a classical finite difference scheme.\n" \
    "\n" \
    "'if(int(x/10)*10==x,1,i)' will draw blank vertical lines on every 10th column of an image.\n" \
    "\n" \
    "Press the 'Help' button for more documentation or read the expression documentation at http://gmic.eu/reference.shtml#section9\n" \
    "\n" \
    "Uses the 'fill' function from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."


#define kPluginDescriptionMarkdown "\n" \
    "Quickly generate or process image from mathematical formula evaluated for each pixel.\n" \
    "Full documentation for [G'MIC](http://gmic.eu/)/[CImg](http://cimg.eu/) expressions is reproduced below and available online from the [G'MIC help](http://gmic.eu/reference.shtml#section9).\n" \
    "The only additions of this plugin are the predefined variables `T` (current time), `K` (render scale), and `X` and `Y` (pixel coordinates in the full-size image).\n" \
    "`x` and `y` are the column and row of the processed buffer: they start at 0 at the lower-left corner of the processed region (the render window within the region of definition), and are at the render scale. Use `X` and `Y` for an expression that gives the same image at any render scale (e.g. in proxy mode) and wherever the processed region starts.\n" \
    "\n" \
    "Uses the 'fill' function from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C (close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. It can be used in commercial applications (see http://cimg.eu).\n" \
    "\n" \
    "### Sample expressions\n" \
    "\n" \
    "- '`j(sin(y/100/K+T/10)*20*K,sin(x/100/K+T/10)*20*K)`' distorts the image with time-varying waves.\n" \
    "- '`0.5*(j(1)-j(-1))`' estimates the X-derivative of an image with a classical finite difference scheme.\n" \
    "- '`if(int(x/10)*10==x,1,i)`' draws blank vertical lines on every 10th column of an image.\n" \
    "- '`sqrt(zr=-1.2+2.4*x/w;zi=-1.2+2.4*y/h;for(i=0,zr*zr+zi*zi<=4&&i<256,t=zr*zr-zi*zi+0.4;zi=2*zr*zi+0.2;zr=t; i=i+1))/255`' draws the Mandelbrot fractal (give it a 1024x1024 image as input).\n" \
    "\n" \
    "### Expression language\n" \
    "\n" \
    "- The expression is evaluated for each pixel of the selected images.\n" \
    "- The mathematical parser understands the following set of functions, operators and variables:\n" \
    "    + __Usual operators:__ `||` (logical or), `&&` (logical and), `|` (bitwise or), `&` (bitwise and), `!=`, `==`, `<=`, `>=`, `<`, `>`, `<<` (left bitwise shift), `>>` (right bitwise shift), `-`, `+`, `*`, `/`, the percent sign (modulo), `^` (power), `!` (logical not), `~` (bitwise not),\n" \
    "       `++`, `--`, `+=`, `-=`, `*=`, `/=`, the percent sign followed by `=`, `&=`, `|=`, `^=`, `>>=`, `<<=` (in-place operators).\n" \
    "    + __Usual math functions:__ `abs()`, `acos()`, `arg()`, `argkth()`, `argmax()`, `argmin()`, `asin()`, `atan()`, `atan2()`, `avg()`, `bool()`, `cbrt()`, `ceil()`, `cos()`, `cosh()`, `cut()`, `exp()`, `fact()`, `fibo()`, `floor()`, `gauss()`, `int()`, `isval()`, `isnan()`, `isinf()`, `isint()`, `isbool()`, `isfile()`, `isdir()`, `isin()`, `kth()`, `log()`, `log2()`, `log10()`, `max()`, `mean()`, med()`, `min()`, `narg()`, `prod()`, `rol()` (left bit rotation), `ror()` (right bit rotation), `round()`, `sign()`, `sin()`, `sinc()`, `sinh()`, `sqrt()`, `std()`, `srand(_seed)`, `sum()`, `tan()`, `tanh()`, `variance()`, `xor()`.\n" \
    "        * '`atan2(y,x)`' is the version of '`atan()`' with two arguments __'y'__ and __'x'__ (as in C/C\\+\\+).\n" \
    "        * '`permut(k,n,with_order)`' computes the number of permutations of __k__ objects from a set of __n__ objects.\n" \
    "        * '`gauss(x,_sigma)`' returns __'exp(-x\\^2/(2\\*s\\^2))/sqrt(2\\*pi\\*sigma\\^2)'__.\n" \
    "        * '`cut(value,min,max)`' returns value if it is in range __\\[min,max\\]__, or __min__ or __max__ otherwise.\n" \
    "        * '`narg(a_1,...,a_N)`' returns the number of specified arguments (here, __N__).\n" \
    "        * '`arg(i,a_1,..,a_N)`' returns the __ith__ argument __a_i__.\n" \
    "        * '`isval()`', '`isnan()`', '`isinf()`', '`isint()`', '`isbool()`' test the type of the given number or expression, and return __0 (false)__ or __1 (true)__.\n" \
    "        * '`isfile()`' (resp. '`isdir()`') returns __0 (false)__ or __1 (true)__ whether its argument is a path to an existing file (resp. to a directory) or not.\n" \
    "        * '`isin(v,a_1,...,a_n)`' returns __0 (false)__ or __1 (true)__ whether the first value __'v'__ appears in the set of other values 'a_i'.\n" \
    "        * '`argmin()`', '`argmax()`', '`kth()`', '`max()`', '`mean()`', '`med()`', '`min()`', '`std()`', '`sum()`' and '`variance()`' can be called with an arbitrary number of scalar/vector arguments.\n" \
    "        * '`round(value,rounding_value,direction)`' returns a rounded value. __'direction'__ can be __\\{ -1=to-lowest \\| 0=to-nearest \\| 1=to-highest \\}__.\n" \
    "    + __Variable names__ below are pre-defined. They can be overridden.\n" \
    "        * '`l`': length of the associated list of images.\n" \
    "        * '`w`': width of the associated image, if any (__0__ otherwise).\n" \
    "        * '`h`': height of the associated image, if any (__0__ otherwise).\n" \
    "        * '`d`': depth of the associated image, if any (__0__ otherwise).\n" \
    "        * '`s`': spectrum of the associated image, if any (__0__ otherwise).\n" \
    "        * '`r`': shared state of the associated image, if any (__0__ otherwise).\n" \
    "        * '`wh`': shortcut for width x height.\n" \
    "        * '`whd`': shortcut for width x height x depth.\n" \
    "        * '`whds`': shortcut for width x height x depth x spectrum (i.e. number of image values).\n" \
    "        * '`im`','`iM`','`ia`','`iv`','`is`','`ip`','`ic`': Respectively the minimum, maximum, average, variance, sum, product and median value of the associated image, if any (__0__ otherwise).\n" \
    "        * '`xm`','`ym`','`zm`','`cm`': The pixel coordinates of the minimum value in the associated image, if any (__0__ otherwise).\n" \
    "        * '`xM`','`yM`','`zM`','`cM`': The pixel coordinates of the maximum value in the associated image, if any (__0__ otherwise).\n" \
    "        * All these variables are considered as __constant values__ by the math parser (for optimization purposes) which is indeed the case most of the time. Anyway, this might not be the case, if function '`resize(#ind,..)`' is used in the math expression. If so, it is safer to invoke functions '`l()`', '`w(_#ind)`', '`h(_#ind)`', ... '`s(_#ind)`' and '`ic(_#ind)`' instead of the corresponding named variables.\n" \
    "        * '`i`': current processed pixel value (i.e. value located at __(x,y,z,c)__) in the associated image, if any (__0__ otherwise).\n" \
    "        * '`iN`': Nth channel value of current processed pixel (i.e. value located at __(x,y,z,N)__) in the associated image, if any (__0__ otherwise). __'N'__ must be an integer in range __\\[0,9\\]__.\n" \
    "        * '`R`','`G`','`B`' and '`A`' are equivalent to '`i0`', '`i1`', '`i2`' and '`i3`' respectively.\n" \
    "        * '`I`': current vector-valued processed pixel in the associated image, if any (__0__ otherwise). The number of vector components is equal to the number of image channels (e.g. __I = \\[ R,G,B \\]__ for a __RGB__ image).\n" \
    "        * You may add '`#ind`' to any of the variable name above to retrieve the information for any numbered image __\\[ind\\]__ of the list (when this makes sense). For instance '`ia#0`' denotes the average value of the first image of the list).\n" \
    "        * '`x`': current processed column of the associated image, if any (__0__ otherwise). In this plugin, the column in the processed buffer at the render scale, from the left of the processed region (the render window within the region of definition).\n" \
    "        * '`y`': current processed row of the associated image, if any (__0__ otherwise). In this plugin, the row in the processed buffer at the render scale, from the bottom of the processed region.\n" \
    "        * '`z`': current processed slice of the associated image, if any (__0__ otherwise).\n" \
    "        * '`c`': current processed channel of the associated image, if any (__0__ otherwise).\n" \
    "        * '`t`': thread id when an expression is evaluated with multiple threads (__0__ means 'master thread').\n" \
    "        * '`T`': current time \\[OpenFX-only\\].\n" \
    "        * '`K`': render scale (1 means full scale, 0.5 means half scale) \\[OpenFX-only\\].\n" \
    "        * '`X`', '`Y`': column and row of the current pixel in the full-size image, i.e. pixel coordinates at render scale 1 (__X=(x+x1+0.5)/K-0.5__, where __x1__ is the left of the processed buffer, in pixels at the render scale: pixel centres map to pixel centres); they do not depend on the render scale or on where the processed region starts. An expression that assigns `X` or `Y` (`X=...`, `const X=...`) keeps its own \\[OpenFX-only\\].\n" \
    "        * '`e`': value of e, i.e. __2.71828...__\n" \
    "        * '`pi`': value of pi, i.e. __3.1415926...__\n" \
    "        * '`u`': a random value between __\\[0,1\\]__, following a uniform distribution.\n" \
    "        * '`g`': a random value, following a gaussian distribution of variance 1 (roughly in __\\[-6,6\\]__).\n" \
    "        * '`interpolation`': value of the default interpolation mode used when reading pixel values  with the pixel access operators (i.e. when the interpolation argument is not explicitly  specified, see below for more details on pixel access operators). Its initial default  value is __0__.\n" \
    "        * '`boundary`': value of the default boundary conditions used when reading pixel values with  the pixel access operators (i.e. when the boundary condition argument is not explicitly  specified, see below for more details on pixel access operators). Its initial default  value is __0__.\n" \
    "    + __Vector calculus:__ Most operators are also able to work with vector-valued elements.\n" \
    "        * '`[ a0,a1,...,aN ]`' defines a __(N+1)__-dimensional vector with scalar coefficients __ak__.\n" \
    "        * '`vectorN(a0,a1,,...,)`' does the same, with the __ak__ being repeated periodically if only a few are specified.\n" \
    "        * In both previous expressions, the __ak__ can be vectors themselves, to be concatenated into a single vector.\n" \
    "        * The scalar element __ak__ of a vector __X__ is retrieved by '`X[k]`'.\n" \
    "        * The sub-vector __\\[ X\\[p\\]...X\\[p+q-1\\] \\]__ (of size __q__) of a vector __X__ is retrieved by '`X[p,q]`'.\n" \
    "        * Equality/inequality comparisons between two vectors is done with operators '`==`' and '`!=`'.\n" \
    "        * Some vector-specific functions can be used on vector values: '`cross(X,Y)`' (cross product), '`dot(X,Y)`' (dot product), '`size(X)`' (vector dimension), '`sort(X,_is_increasing,_chunk_size)`' (sorting values), '`reverse(A)`' (reverse order of components), '`shift(A,_length,_boundary_conditions)`' and '`same(A,B,_nb_vals,_is_case_sensitive)`' (vector equality test).\n" \
    "        * Function '`normP(u1,...,un)`' computes the LP-norm of the specified vector (`P` being an __unsigned integer__ constant or __'inf__'). If `P` is omitted, the L2 norm is used.\n" \
    "        * Function '`resize(A,size,_interpolation,_boundary_conditions)`' returns a resized version of a vector __'A'__ with specified interpolation mode. __'interpolation'__ can be __\\{ -1=none (memory content) \\| 0=none \\| 1=nearest \\| 2=average \\| 3=linear \\| 4=grid \\| 5=bicubic \\| 6=lanczos \\}__, and __'boundary_conditions'__  can be __\\{ 0=dirichlet \\| 1=neumann \\| 2=periodic \\| 3=mirror \\}__.\n" \
    "        * Function '`find(A,B,_is_forward,_starting_indice)`' returns the index where sub-vector __B__ appears in vector __A__, (or __-1__ if __B__ is not found in __A__). Argument __A__ can be also replaced by an image indice __#ind__.\n" \
    "        * A __2__-dimensional vector may be seen as a complex number and used in those particular functions/operators: '`**`' (complex multiplication), '`//`' (complex division), '`^^`' (complex exponentiation), '`**=`' (complex self-multiplication), '`//=`' (complex self-division), '`^^=`' (complex self-exponentiation), '`cabs()`' (complex modulus), '`carg()`' (complex argument), '`cconj()`' (complex conjugate), '`cexp()`' (complex exponential) and '`clog()`' (complex logarithm).\n" \
    "        * A __MN__-dimensional vector may be seen as a __M__ x __N__ matrix and used in those particular functions/operators: '`*`' (matrix-vector multiplication), '`det(A)`' (determinant), '`diag(V)`' (diagonal matrix from a vector), '`eig(A)`' (eigenvalues/eigenvectors), '`eye(n)`' (n x n identity matrix), '`inv(A)`' (matrix inverse), '`mul(A,B,_nb_colsB)`' (matrix-matrix multiplication), '`pseudoinv(A,_nb_colsA)`', '`rot(u,v,w,angle)`' (3d rotation matrix), '`rot(angle)`' (2d rotation matrix), '`solve(A,B,_nb_colsB)`' (least-square solver of linear system A.X = B), '`svd(A,_nb_colsA)`' (singular value decomposition), '`trace(A)`' (matrix trace) and '`transp(A,nb_colsA)`' (matrix transpose). Argument '`nb_colsB`' may be omitted if it is equal to __1__.\n" \
    "        * Specifying a vector-valued math expression as an argument of a command that operates on image values (e.g. '`fill`') modifies the whole spectrum range of the processed image(s), for each spatial coordinates __(x,y,z)__. The command does not loop over the __C__-axis in this case.\n" \
    "    + __String manipulation:__ Character strings are defined and managed as vectors objects.\n" \
    "       Dedicated functions and initializers to manage strings are\n" \
    "        * `[ 'string' ]` and `'string'` define a vector whose values are the ascii codes of the specified __character string__ (e.g. `'foo'` is equal to __\\[ 102,111,111 \\]__).\n" \
    "        * `_'character'` returns the (scalar) ascii code of the specified character (e.g. `_'A'` is equal to __65__).\n" \
    "        * A special case happens for __empty__ strings: Values of both expressions `[ '' ]` and `''` are __0__.\n" \
    "        * Functions '`lowercase()`' and '`uppercase()`' return string with all string characters lowercased or uppercased.\n" \
    "        * Function '`stov(str,_starting_indice,_is_strict)`' parses specified string '`str`' and returns the value contained in it.\n" \
    "        * Function '`vtos(expr,_nb_digits,_siz)`' returns a vector of size '`siz`' which contains the ascii representation of values described by expression '`expr`'. '`nb_digits`' can be __\\{ -1=auto-reduced \\| 0=all \\| >0=max number of digits \\}__.\n" \
    "        * Function '`echo(str1,str2,...,strN)`' prints the concatenation of given string arguments on the console.\n" \
    "        * Function '`cats(str1,str2,...,strN,siz)`' returns the concatenation of given string arguments as a new vector of size '`siz`'.\n" \
    "    + __Special operators__ can be used:\n" \
    "        * '`;`': expression separator. The returned value is always the last encountered expression. For instance expression '`1;2;pi`' is evaluated as '`pi`'.\n" \
    "        * '`=`': variable assignment. Variables in mathematical parser can only refer to numerical values (vectors or scalars). Variable names are case-sensitive. Use this operator in conjunction with '`;`' to define more complex evaluable expressions, such as '`t=cos(x);3*t^2+2*t+1`'. These variables remain __local__ to the mathematical parser and cannot be accessed outside  the evaluated expression.\n" \
    "        * Variables defined in math parser may have a __constant__ property, by specifying keyword `const` before the variable name (e.g. `const foo = pi/4;`). The value set to such a variable must be indeed a `constant scalar`. Constant variables allows certain types of optimizations in the math JIT compiler.\n" \
    "    + The following __specific functions__ are also defined:\n" \
    "        * '`u(max)`' or '`u(min,max)`': return a random value between __\\[0,max\\]__ or __\\[min,max\\]__, following a uniform distribution.\n" \
    "        * '`i(_a,_b,_c,_d,_interpolation_type,_boundary_conditions)`': return the value of the pixel located at position __(a,b,c,d)__ in the associated image, if any (__0__ otherwise). __'interpolation_type'__ can be __\\{ 0=nearest neighbor \\| other=linear \\}__. __'boundary_conditions'__ can be __\\{ 0=dirichlet \\| 1=neumann \\| 2=periodic \\| 3=mirror \\}__. Omitted coordinates are replaced by their default values which are respectively `x, y, z, c, interpolation` and `boundary`. For instance command '`fill 0.5*(i(x+1)-i(x-1))`' will estimate the X-derivative of an image with a classical finite difference scheme.\n" \
    "        * '`j(_dx,_dy,_dz,_dc,_interpolation_type,_boundary_conditions)`' does the same for the pixel located at position __(x+dx,y+dy,z+dz,c+dc)__ (pixel access relative to the current coordinates).\n" \
    "        * '`i[offset,_boundary_conditions]`' returns the value of the pixel located at specified __'offset'__ in the associated image buffer (or __0__ if offset is out-of-bounds).\n" \
    "        * '`j[offset,_boundary_conditions]`' does the same for an offset relative to the current pixel coordinates __(x,y,z,c)__.\n" \
    "        * '`i(#ind,_x,_y,_z,_c,_interpolation,_boundary_conditions)`', '`j(#ind,_dx,_dy,_dz,_dc,_interpolation,_boundary_conditions)`', '`i[#ind,offset,_boundary_conditions]`' and '`i[offset,_boundary_conditions]`' are similar expressions used to access pixel values for any numbered image __\\[ind\\]__ of the list.\n" \
    "        * '`I/J[offset,_boundary_conditions]`' and '`I/J(#ind,_x,_y,_z,_interpolation,_boundary_conditions)`' do the same as '`i/j[offset,_boundary_conditions]`' and '`i/j(#ind,_x,_y,_z,_c,_interpolation,_boundary_conditions)`' but return a vector instead of a scalar (e.g. a vector __\\[ R,G,B \\]__ for a pixel at __(a,b,c)__ in a color image).\n" \
    "        * '`sort(#ind,_is_increasing,_axis)`' sorts the values in the specified image __\\[ind\\]__.\n" \
    "        * '`crop(_#ind,_x,_y,_z,_c,_dx,_dy,_dz,_dc,_boundary_conditions)`' returns a vector whose values come from the cropped region of image __\\[ind\\]__ (or from default image selected if '`ind`' is not specified). Cropped region starts from point __(x,y,z,c)__ and has a size of __dx x dy x dz x dc__. Arguments for coordinates and sizes can be omitted if they are not ambiguous (e.g. '`crop(#ind,x,y,dx,dy)`' is a valid invocation of this function).\n" \
    "        * '`draw(_#ind,S,x,y,z,c,dx,_dy,_dz,_dc,_opacity,_M,_max_M)`' draws a sprite __S__ in image __\\[ind\\]__ (or in default image selected if '`ind`' is not specified) at coordinates __(x,y,z,c)__. The size of the sprite __dx x dy x dz x dc__ must be specified. You can also specify a corresponding opacity mask __M__ if its size matches __S__.\n" \
    "        * '`resize(#ind,w,_h,_d,_s,_interp,_boundary_conditions,cx,_cy,_cz,_cc)`' resizes an image of the associated list with specified dimension and interpolation method. When using this, function, you should consider retrieving the (non-constant) image dimensions using the dynamic functions '`w(_#ind)`', '`h(_#ind)`', '`d(_#ind)`', '`s(_#ind)`', '`wh(_#ind)`', '`whd(_#ind)`' and '`whds(_#ind)`' instead of the corresponding constant variables.\n" \
    "        * '`if(condition,expr_then,_expr_else)`': return value of '`expr_then`' or '`expr_else`', depending on the value of '`condition`' __(0=false, other=true)__. '`expr_else`' can be omitted in which case __0__ is returned if the condition does not hold. Using the ternary operator '`condition?expr_then[:expr_else]`' gives an equivalent expression. For instance, expressions '`if(int(x/10)*10==x,255,i)`' and '`x-int(x/10)*10?i:255`' both draw blank vertical lines on every 10th column of an image.\n" \
    "        * '`dowhile(expression,_condition)`' repeats the evaluation of '`expression`' until '`condition`' vanishes (or until '`expression`' vanishes if no '`condition`' is specified). For instance, the expression: '`if(N<2,N,n=N-1;F0=0;F1=1;dowhile(F2=F0+F1;F0=F1;F1=F2,n=n-1))`' returns the Nth value of the Fibonacci sequence, for __N>=0__ (e.g., __46368__ for __N=24__). '`dowhile(expression,condition)`' always evaluates the specified expression at least once, then check for the loop condition. When done, it returns the last value of '`expression`'.\n" \
    "        * '`for(init,condition,_procedure,body)`' first evaluates the expression '`init`', then iteratively evaluates '`body`' (followed by '`procedure`' if specified) while '`condition`' is verified (i.e. not zero). It may happen that no iteration is done, in which case the function returns __nan__. Otherwise, it returns the last value of '`body`'. For instance, the expression: '`if(N<2,N,for(n=N;F0=0;F1=1,n=n-1,F2=F0+F1;F0=F1;F1=F2))`' returns the __Nth__ value of the Fibonacci sequence, for __N>=0__ (e.g., __46368__ for __N=24__).\n" \
    "        * '`whiledo(condition,expression)`' is exactly the same as '`for(init,condition,expression)`' without the specification of an initializing expression.\n" \
    "        * '`break()`' and '`continue()`' respectively breaks and continues the current running bloc (loop, init or main environment).\n" \
    "        * '`date(attr,path)`' returns the date attribute for the given 'path' (file or directory), with __'attr'__ being __\\{ 0=year \\| 1=month \\| 2=day \\| 3=day of week \\| 4=hour \\| 5=minute \\| 6=second \\}__, or a vector of those values.\n" \
    "        * '`date(_attr)` returns the specified attribute for the current (locale) date.\n" \
    "        * '`print(expr1,expr2,...)` or '`print(#ind)` prints the value of the specified expressions (or image information) on the console, and returns the value of the last expression (or __nan__ in case of an image). Function '`prints(expr)`' also prints the string composed of the ascii characters defined by the vector-valued expression (e.g. '`prints('Hello')`').\n" \
    "        * '`debug(expression)` prints detailed debug information about the sequence of operations done by the math parser to evaluate the expression (and returns its value).\n" \
    "        * '`display(_X,_w,_h,_d,_s)` or '`display(#ind)` display the contents of the vector '`X`' (or specified image) and wait for user events. if no arguments are provided, a memory snapshot of the math parser environment is displayed instead.\n" \
    "        * '`init(expression)` and '`end(expression)` evaluates the specified expressions only once, respectively at the beginning and end of the evaluation procedure, and this, even when multiple evaluations are required (e.g. in '`fill init(foo=0);++foo`').\n" \
    "        * '`copy(dest,src,_nb_elts,_inc_d,_inc_s,_opacity)` copies an entire memory block of '`nb_elts`' elements starting from a source value '`src`' to a specified destination '`dest`', with increments defined by '`inc_d`' and '`inc_s`' respectively for the destination and source pointers.\n" \
    "        * '`unref(a,b,...)` destroys references to the named variable given as arguments.\n" \
    "        * '`stats(_#ind)` returns the statistics vector of the running image __\\[ind\\]__, i.e the vector __\\[ im,iM,ia,iv,xm,ym,zm,cm,xM,yM,zM,cM,is,ip \\]__ (14 values).\n" \
    "        * '`_(expr)` just ignores its arguments (mainly useful for debugging).\n" \
    "    + __User-defined macros:__\n" \
    "        * Custom macro functions can be defined in a math expression, using the assignment operator '`=`', e.g. '`foo(x,y) = cos(x + y); result = foo(1,2) + foo(2,3)`'.\n" \
    "        * Trying to override a built-in function (e.g. '`abs()`') has no effect.\n" \
    "        * Overloading macros with different number of arguments is possible. Re-defining a previously defined macro with the same number of arguments discards its previous definition.\n" \
    "        * Macro functions are indeed processed as __macros__ by the mathematical evaluator. You should avoid invoking them with arguments that are themselves results of assignments or self-operations. For instance, '`foo(x) = x + x; z = 0; foo(++z)`' returns __'4'__ rather than expected value __'2'__.\n" \
    "        * When substituted, macro arguments are placed inside parentheses, except if a number sign '`#`' is located just before or after the argument name. For instance, expression '`foo(x,y) = x*y; foo(1+2,3)`' returns __'9'__ (being substituted as '`(1+2)*(3)`'), while expression '`foo(x,y) = x#*y#; foo(1+2,3)`' returns __'7'__ (being substituted as '`1+2*3`').\n" \
    "        * Number signs appearing between macro arguments function actually count for '`empty`' separators. They may be used to force the substitution of macro arguments in unusual places, e.g. as in '`str(N) = ['I like N#'];`'.\n" \
    "    + __Multi-threaded__ and __in-place__ evaluation:\n" \
    "        * If your image data are large enough and you have several CPUs available, it is likely that the math expression passed to a '`fill`' or '`input`' command is evaluated in parallel, using multiple computation threads.\n" \
    "        * Starting an expression with '`:`' or '`*`' forces the evaluations required for an image to be run in parallel, even if the amount of data to process is small (beware, it may be slower to evaluate in this case!). Specify '`:`' (instead of '`*`') to avoid possible image copy done before evaluating the expression (this saves memory, but do this only if you are sure this step is not required!)\n" \
    "        * If the specified expression starts with '`>`' or '`<`', the pixel access operators '`i()`', '`i[]`', '`j()`' and '`j[]`' return values of the image being currently modified, in forward ('`>`') or backward ('`<`') order. The multi-threading evaluation of the expression is also disabled in this case.\n" \
    "        * Function '`critical(operands)`' forces the execution of the given operands in a single thread at a time.\n" \
    "    + Expressions '`i(_#ind,x,_y,_z,_c)=value`', '`j(_#ind,x,_y,_z,_c)=value`', '`i[_#ind,offset]=value`' and '`j[_#ind,offset]=value`' set a pixel value at a different location than the running one in the image __[ind]__ (or in the associated image if argument '`#ind`' is omitted), either with global coordinates/offsets (with '`i(...)`' and '`i[...]`'), or relatively to the current position __(x,y,z,c)__ (with '`j(...)`' and '`j[...]`'). These expressions always return '`value`'.\n" \
    ""

#define kPluginIdentifier    "net.sf.cimg.CImgExpression"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.2: NaN/inf-safe premultiply (SupportExt #73, #79);
//              X and Y: pixel coordinates in the full-size image (x and y are buffer indices at the render scale, #297); the '*' and ':' expression prefixes work;
//              T keeps all its digits (%.17g)
// #271, in the current minor versions: a Fringe checkbox on the mask of the plug-ins with a Mask input
//      (off by default) applies the effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult, where there is one
//      (off by default), divides and re-multiplies by 1 - alpha
// in the current minor versions: the host may not render parts of a frame in parallel (the result depends
//      on the whole image)
// in the current minor versions: in the general context, the time domain is the frame range of the connected Source
//      (optional; the Mask never counts), the spec's rule applied to the connected non-mask inputs; a host that
//      follows the OFX spec made it infinite; with no Source connected, the host decides (Natron#3010)
// version 3.0 (#557; version 2 kept): the weight of the mask (after Invert Mask and Fringe) times Mix is
//              clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the
//              effect (version 2 keeps the raw mask)
// in place (version 3 is not released, openfx-supportext#414): with (Un)premult checked, the colour is divided by
//      the input alpha only where it is in (0, 1) and multiplied back by that alpha (black where it is 0 or less,
//      processed as it is where it is 1 or more), and the alpha is left unchanged (A is then disabled);
//      connecting a premultiplied Source no longer checks (Un)premult
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kVersionPremultReference 3 // the first major version with the reference (un)premult rule
                                   // (PremultRuleEnum::ePremultRuleReference, openfx-supportext#414)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 2 // the minor version of the obsolete version 2

#define kSupportsComponentRemapping 0 // components may be used in the expression, even if not processed
#define kSupportsTiles 0 // Expression effect can only be computed on the whole image
#define kSupportsMultiResolution 0
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe
// an expression may read any pixel of the image, and statistics of the whole image: the host must not split a frame
// into render windows rendered in parallel (kOfxImageEffectPluginPropHostFrameThreading), with or without OpenMP
#define kHostFrameThreading false
#define kSupportsRGBA true
#define kSupportsRGB true
#define kSupportsXY true
#define kSupportsAlpha true

#define kParamExpression "expression"
#define kParamExpressionLabel "Expression"
#define kParamExpressionHint "G'MIC/CImg expression, see the plugin description/help, or http://gmic.eu/reference.shtml#section9"
#define kParamExpressionDefault "i"

#define kParamHelp "help"
#define kParamHelpLabel "Help..."
#define kParamHelpHint "Display help for writing G'MIC expressions."


/// Expression plugin
struct CImgExpressionParams
{
    std::string expr;
};

class CImgExpressionPlugin
    : public CImgFilterPluginHelper<CImgExpressionParams, true>
{
public:

    CImgExpressionPlugin(OfxImageEffectHandle handle,
                         int majorVersion)
        : CImgFilterPluginHelper<CImgExpressionParams, true>(handle, /*usesMask=*/false, kSupportsComponentRemapping, kSupportsTiles, kSupportsMultiResolution, kSupportsRenderScale, /*defaultUnpremult=*/ true)
    {
        setMaskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) );
        setPremultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        _expr  = fetchStringParam(kParamExpression);
        assert(_expr);
    }

    virtual void getValuesAtTime(double time,
                                 CImgExpressionParams& params) OVERRIDE FINAL
    {
        _expr->getValueAtTime(time, params.expr);
    }

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& /*renderScale*/,
                        const CImgExpressionParams& /*params*/,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        *roi = rect;
    }

    virtual void render(const RenderArguments &args,
                        const CImgExpressionParams& params,
                        int x1,
                        int y1,
                        cimg_library::CImg<cimgpix_t>& /*mask*/,
                        cimg_library::CImg<cimgpix_t>& cimg,
                        int /*alphaChannel*/) OVERRIDE FINAL
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        if ( params.expr.empty() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        // The predefined variables are assignments prepended to the expression.
        const std::string vars = predefinedVariables(args.time, args.renderScale, x1, y1, params.expr);
        std::string expr;
        if ( hasEvaluationPrefix(params.expr) ) {
            // the prefix must stay the first character
            expr = params.expr.substr(0, 1) + vars + params.expr.substr(1);
        } else {
            expr = vars + params.expr;
        }
        try {
            cimg.fill(expr.c_str(), true);
        } catch (const cimg_library::CImgArgumentException& e) {
            setPersistentMessage( Message::eMessageError, "", e.what() );
            throwSuiteStatusException(kOfxStatFailed);
        }
    }

    virtual bool isIdentity(const IsIdentityArguments & /*args*/,
                            const CImgExpressionParams& /*params*/) OVERRIDE FINAL
    {
        return false;
    };

    /* Override the clip preferences, we need to say we are setting the frame varying flag */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL
    {
        CImgFilterPluginHelperBase::getClipPreferences(clipPreferences); // components (#251)
        clipPreferences.setOutputFrameVarying(true);
        clipPreferences.setOutputHasContinuousSamples(true);
    }

    virtual void changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName) OVERRIDE FINAL
    {
        if (paramName == kParamHelp) {
            sendMessage(Message::eMessageMessage, "", kPluginDescriptionMarkdown);
        } else {
            CImgFilterPluginHelper<CImgExpressionParams, true>::changedParam(args, paramName);
        }
    }

private:

    // The CImg fill() prefixes that select the evaluation mode: '<' and '>' (in-place, backward or forward
    // order), '*' (parallel evaluation) and ':' (parallel evaluation without an input copy).
    // '+' is not one of them here: "T=...;+expr" was always a unary plus.
    static bool hasEvaluationPrefix(const std::string& expr)
    {
        if ( expr.empty() ) {
            return false;
        }
        const char c = expr[0];

        return c == '<' || c == '>' || c == '*' || c == ':';
    }

    // A character of a CImg math parser identifier.
    static bool isIdentifierChar(char c)
    {
        return std::isalnum( static_cast<unsigned char>(c) ) || c == '_';
    }

    // Whether expr uses the one-letter variable name as a whole identifier, and never assigns it
    // ("name=", but not "name==", or "const name"): an expression that defines its own X or Y, e.g. as a
    // constant or a vector, keeps it.
    static bool usesUnassignedVariable(const std::string& expr,
                                       char name)
    {
        const std::size_t n = expr.size();
        bool used = false;

        for (std::size_t i = 0; i < n; ++i) {
            if ( (expr[i] != name) ||
                 ( (i > 0) && isIdentifierChar(expr[i - 1]) ) ||
                 ( (i + 1 < n) && isIdentifierChar(expr[i + 1]) ) ) {
                continue;
            }
            std::size_t next = i + 1;
            while ( (next < n) && std::isspace( static_cast<unsigned char>(expr[next]) ) ) {
                ++next;
            }
            if ( (next < n) && (expr[next] == '=') && ( (next + 1 >= n) || (expr[next + 1] != '=') ) ) {
                return false; // name=...
            }
            std::size_t prev = i;
            while ( (prev > 0) && std::isspace( static_cast<unsigned char>(expr[prev - 1]) ) ) {
                --prev;
            }
            if ( (prev >= 5) && (expr.compare(prev - 5, 5, "const") == 0) &&
                 ( (prev == 5) || !isIdentifierChar(expr[prev - 6]) ) ) {
                return false; // const name
            }
            used = true;
        }

        return used;
    }

    // T (time), K (render scale), and X and Y, the pixel coordinates in the full-size image, if the expression
    // uses them without defining them. x and y are the column and row in the processed buffer, at the render
    // scale, from its lower-left corner (x1, y1) in pixel coordinates at the render scale (#297). X and Y map
    // pixel centres: X=(x+x1+0.5)/K-0.5, so that they are x+x1 at scale 1, and a render at scale K samples the
    // full-size image as a box downscale does. Expressions that do not use X or Y are evaluated as before.
    static std::string predefinedVariables(double time,
                                           const OfxPointD& renderScale,
                                           int x1,
                                           int y1,
                                           const std::string& userExpr)
    {
        char buf[256];
        // K: %g, as before (CImgExpression 2.1)
        snprintf(buf, sizeof(buf), "T=%.17g;K=%g;", time, renderScale.x);
        std::string vars(buf);
        if ( usesUnassignedVariable(userExpr, 'X') ) {
            snprintf(buf, sizeof(buf), "X=(x+%.1f)/%.17g-0.5;", x1 + 0.5, renderScale.x);
            vars += buf;
        }
        if ( usesUnassignedVariable(userExpr, 'Y') ) {
            snprintf(buf, sizeof(buf), "Y=(y+%.1f)/%.17g-0.5;", y1 + 0.5, renderScale.y);
            vars += buf;
        }

        return vars;
    }

    // params
    StringParam *_expr;
};


mDeclarePluginFactoryVersioned(CImgExpressionPluginFactory, {ofxsThreadSuiteCheck(); cimgFFTLoad();}, {});

template<unsigned int majorVersion>
void
CImgExpressionPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }

    // basic labels
    desc.setLabels(kPluginName, "G'MIC Expr", kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    if ( desc.getPropertySet().propGetDimension(kNatronOfxPropDescriptionIsMarkdown, false) ) {
        desc.setPluginDescription(kPluginDescriptionMarkdown, false);
        desc.setDescriptionIsMarkdown(true);
    } else {
        desc.setPluginDescription(kPluginDescription);
    }

    // add supported context
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // add supported pixel depths
    //desc.addSupportedBitDepth(eBitDepthUByte);
    //desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(kHostFrameThreading);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(true);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
}

template<unsigned int majorVersion>
void
CImgExpressionPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                             ContextEnum context)
{
    // create the clips and params
    PageParamDescriptor *page = CImgExpressionPlugin::describeInContextBegin(desc, context,
                                                                             kSupportsRGBA,
                                                                             kSupportsRGB,
                                                                             kSupportsXY,
                                                                             kSupportsAlpha,
                                                                             kSupportsTiles,
                                                                             /*processRGB=*/ true,
                                                                             /*processAlpha*/ false,
                                                                             /*processIsSecret=*/ false);
    {
        StringParamDescriptor *param = desc.defineStringParam(kParamExpression);
        param->setLabel(kParamExpressionLabel);
        param->setHint(kParamExpressionHint);
        param->setDefault(kParamExpressionDefault);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamHelp);
        param->setLabel(kParamHelpLabel);
        param->setHint(kParamHelpHint);
        if (page) {
            page->addChild(*param);
        }
    }

    CImgExpressionPlugin::describeInContextEnd(desc, context, page, /*hasUnpremult=*/ true, /*hasMask=*/ true,
                                               ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
}

template<unsigned int majorVersion>
ImageEffect*
CImgExpressionPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                          ContextEnum /*context*/)
{
    return new CImgExpressionPlugin(handle, majorVersion);
}

// version 2 is kept for backward compatibility (the raw mask weight)
static CImgExpressionPluginFactory<2> pold(kPluginIdentifier, kPluginVersionMinorV2);
static CImgExpressionPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(pold)
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
