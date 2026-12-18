/* SPDX-License-Identifier: GPL-2.0-or-later */
/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2026 The Natron Developers
 * Port of colour-transfer, https://github.com/frcs/colour-transfer, (c) F. Pitie 2007,
 * used under GPL-2.0-or-later with the author's permission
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
 * pitie.h: colour distribution transfer by the iterative distribution
 * transfer (IDT) of F. Pitie, A. Kokaram and R. Dahyot:
 *  - "N-dimensional probability density function transfer and its
 *    application to colour transfer", ICCV 2005;
 *  - "Automated colour grading using colour distribution transfer",
 *    CVIU 107(1-2), 2007 (rotations, relaxation).
 * It follows the authors' MATLAB code, https://github.com/frcs/colour-transfer
 * ((c) F. Pitie 2007, commit 50397f0, GPL-2.0 as its LICENSE file says; this port
 * is under the GPL with openfx-misc, so OFX_LICENSE=COMMERCIAL builds leave it
 * out, with MATCHGRADE_NO_PITIE): pdf_transfer.m and its
 * pdf_transfer1D (the 1D transfer, bins, damping, relaxation),
 * colour_transfer_IDT.m (the random rotations) and generate_rotations.m (the
 * optimised rotations, shipped here as a table) and regrain.m (the regraining
 * post-process, with MATLAB's documented bilinear imresize). pitie.py is a
 * readable NumPy implementation that this header is tested against; the
 * comments say where this code departs from the
 * MATLAB code (weights, the extension outside the data range, the seeded
 * generator, the "- 1" bin offset, which is optional).
 *
 * The published pdf_transfer.m maps every projection one bin too low (a "- 1"
 * applied to 0-based bin coordinates, reported upstream as
 * https://github.com/frcs/colour-transfer/issues/1). This code corrects it by
 * default; Params::matlabOffset reproduces it, for comparisons with the
 * published code only.
 *
 * It is the method of MatchGrade's task "Match Different Clip (Pitié)",
 * specified in MatchGrade.md, section 12.
 *
 * Standard library only. Header-only. Deterministic given the seed.
 * Memory: the moved Source samples and their displacement (6 doubles per
 * Source sample), plus bins doubles per projection; subsetIndices() bounds
 * the samples of each input to 2^18 (MatchGrade.md, section 12.1).
 */

#ifndef openfx_misc_pitie_h
#define openfx_misc_pitie_h

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// SupportExt's OFXS_PI (ofxsMacros.h) in the plug-in, which includes it first;
// this definition serves the standalone tests
#ifndef OFXS_PI
#define OFXS_PI 3.14159265358979323846264338327950288
#endif

namespace OFX {
namespace Pitie {
// The optimised sequence of generate_rotations.m (seed 0 of pitie.py's
// SplitMix64 for the random starts), rows = axes: pitie.py gen_rotations.py.
static const int kOptimisedRotationCount = 50;
static const double kOptimisedRotations[kOptimisedRotationCount][9] = {
    { 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 }, // 0
    { 0.666666773618571, 0.6666666491262865, 0.3333331545102196, 0.6666665387242368, -0.33333347017543563, -0.6666667261880165, 0.3333333753146679, -0.6666666157855685, 0.6666666965570935 }, // 1
    { 0.7886532202145871, -0.5774101485791112, 0.21124303198688246, 0.5773502284398736, 0.5773502204293872, -0.5773503586996059, -0.21140674531714423, -0.577290432354449, -0.7886969917188891 }, // 2
    { 0.4081748855652619, -0.8164966248377737, -0.4083215943619799, 0.7071490662188273, -8.476470777366759e-05, 0.7070644885445633, -0.5773503796999067, -0.5773502008689936, 0.577350226999961 }, // 3
    { 0.9108873728819463, -0.24429482131764643, -0.3325721488663859, 0.24297698398744674, -0.3338910724651228, 0.9107573425344724, -0.3335361737152424, -0.9104047407639411, -0.24477914293896985 }, // 4
    { 0.2441761185073398, -0.9106252613062796, 0.3333761488492532, -0.3331739166771206, 0.24407547815843497, 0.9107262498730112, 0.910699272206098, 0.333449837955578, 0.24379918205499 }, // 5
    { 0.5788620264928215, 0.5773518742140268, -0.5758329337804279, 0.6453653448460537, -0.7560205122055239, -0.10925455046006734, 0.49841982901602, 0.308379309400044, 0.8102344571650808 }, // 6
    { -0.33001491481672685, -0.9421902954538133, -0.058031053334958546, 0.4853329573981486, -0.11662426871791043, -0.8665164166991758, 0.809655529507256, -0.3141277241802591, 0.4957637506309388 }, // 7
    { 0.9807278301576243, 0.18751231710504904, -0.054882183704855196, -0.16352232092256516, 0.6340392763890048, -0.7558138967736732, -0.10692695504135395, 0.7502221850425397, 0.6524824130622845 }, // 8
    { 0.8362815719535357, -0.4235200158032131, -0.3482297066951205, 0.24040878277997024, 0.8540333708362741, -0.4613356897751182, -0.4927846888583056, -0.30208905592900426, -0.8160303013459402 }, // 9
    { 0.8411013273590741, 0.5134120161186537, 0.17016656199084182, 0.1511790814101961, 0.0789169324151174, -0.9853512080076612, -0.5193201733601082, 0.8545058334986176, -0.011240020376313217 }, // 10
    { -0.06286501215220777, -0.8593518314566434, -0.5075060788002598, 0.7773696344318447, 0.27674319796250324, -0.5648979145339332, 0.625894912673368, -0.43003212921082956, 0.6506365545648334 }, // 11
    { 0.25235654583201717, -0.4855217003482416, -0.8370094696397917, 0.9472528264370315, -0.05264700458760729, 0.3161334776878393, 0.1975557050119997, 0.8726379383220195, -0.44662598672525444 }, // 12
    { 0.6529028156471401, 0.7264212659446738, 0.2145461668344932, 0.7571842988068392, -0.6185672586579918, -0.20987254264608438, 0.01974464384160355, -0.2994773629169239, 0.9538990817376298 }, // 13
    { 0.8279018446965116, 0.13188738603025899, -0.5451460840492379, 0.5044199146737658, 0.24989034992910394, 0.8265079326254654, 0.24523271647279027, -0.959249983277777, 0.14035805767023313 }, // 14
    { 0.7622254233553724, 0.5998607494231292, -0.24326834009431944, -0.25099091011819985, 0.620295362131054, 0.7431266559320441, 0.5966707358575255, -0.5053718878412475, 0.6233644904476132 }, // 15
    { 0.9528113854556779, -0.27528790566351563, 0.12793370447785407, -0.22692062211154998, -0.3659724122688406, 0.9025359963561747, -0.2016370377845765, -0.8889773689208974, -0.41117118398538127 }, // 16
    { 0.7219527189567191, -0.1585613850826523, -0.673529924169425, -0.12495249308105676, 0.9275123066483976, -0.3522893632918788, 0.6805667829565568, 0.3384955068777664, 0.6498073912781595 }, // 17
    { 0.4888751791952315, -0.8175538952943887, -0.3043134690673454, 0.27976834032302583, -0.18347985238059017, 0.9423719114677053, 0.8262752174183428, 0.5458395112662412, -0.13902695069986043 }, // 18
    { 0.956679693548883, -0.2808723057260186, 0.0766466687297316, -0.13581050054726518, -0.6633883070163958, -0.7358474448246876, -0.2575256722975721, -0.6935608855681453, 0.6727955306908733 }, // 19
    { 0.5712043077808135, -0.1337123784156935, -0.8098435889917632, 0.7424942766320765, -0.33641626998967294, 0.5792463573082226, -0.349896967607968, -0.932172244354365, -0.09288174693713946 }, // 20
    { 0.9245862508891003, 0.3380082405787661, -0.17575748623511003, 0.10018478377058375, 0.2293822081822567, 0.9681667272067727, 0.36756397234723587, -0.9127618702982058, 0.17822035338883666 }, // 21
    { 0.7641600238235039, 0.43753367256011, 0.47394487376289307, -0.6351806464508494, 0.638323881619693, 0.43484269400353204, 0.11227201060078787, 0.6333300147079963, -0.7656945135663608 }, // 22
    { 0.734985418597323, -0.2634820016486603, 0.6247989030532409, -0.6689503424601163, -0.13102980563530914, 0.7316670208214023, -0.11091381235811462, -0.9557240317384452, -0.2725613717785418 }, // 23
    { -0.0799299472700339, -0.2058432087660257, -0.975315219267246, 0.5318960453403816, 0.8186981500317165, -0.21637914891668214, 0.8430289440349437, -0.5360614820517806, 0.04404868874071424 }, // 24
    { 0.9186882427307198, -0.028105268233060844, -0.39398224143467403, 0.3089004416975975, 0.6727474624353493, 0.6723030335390637, 0.246155296078251, -0.7393381808647149, 0.6267269138375043 }, // 25
    { -0.33655110468665983, 0.9103745788506844, 0.24073113657486878, 0.8995955481793365, 0.23527361117061765, 0.36793230027092744, 0.2783185290815334, 0.3403886808769891, -0.8981505120528044 }, // 26
    { 0.5779625636519943, -0.37630188708829226, 0.7241244125083787, 0.5164372481406837, -0.5183933808847967, -0.6815870240752153, 0.6318637857558325, 0.7678966026937614, -0.10527565635837793 }, // 27
    { -0.06627203732997268, 0.9545933004563708, -0.2904473236095451, 0.16459090333442314, 0.29755816804096175, 0.9404089382665741, -0.9841330456842171, -0.014517828898281838, 0.17683715965935143 }, // 28
    { 0.5866640267395608, 0.6458331602021716, 0.4885947696332822, 0.4500585230968903, 0.2415698713253385, -0.8597042067221176, -0.6732552602969917, 0.7242537721345575, -0.14894236479690623 }, // 29
    { -0.2972433260855286, -0.7684007637978606, 0.5667509782016056, -0.4020709896475507, 0.6391181461250963, 0.6556423678938536, 0.8660169307706699, 0.03298880853387622, 0.4989252590619802 }, // 30
    { 0.3197133370561439, -0.23107248842030664, 0.9189063538814344, 0.9475086739721782, 0.07462151753538891, -0.3109002120748717, 0.0032702990549978717, 0.970070685164727, 0.24280068148200884 }, // 31
    { 0.7309635721540103, 0.6778761386516067, 0.07858878310953113, 0.6181970536740984, -0.7065417131344723, 0.34442881765274663, 0.28900633040214285, -0.20318156473408922, -0.9355172861789859 }, // 32
    { 0.1382893633386708, 0.7496733309680238, -0.6471985389528419, 0.5122569883437081, 0.50513548094091, 0.6945724755471021, -0.847625406580302, 0.42758395986039943, 0.31417053870418554 }, // 33
    { 0.5801772871457211, -0.16190523574789345, 0.798236186925681, 0.7887559943305807, 0.356092349415849, -0.5010610941742313, 0.20312138461473767, -0.9203178436414889, -0.3343004184670902 }, // 34
    { 0.17933276132140205, -0.17996757270892638, -0.9671873828220147, 0.9505311177377286, -0.221766431175709, 0.21750918191160123, 0.2536342936771476, 0.9583482262606046, -0.1312947915724292 }, // 35
    { 0.5507703932724989, -0.6036198773980948, -0.5764503599655101, 0.15591915141953555, -0.6040783477590655, 0.7815232357321753, 0.819964140749502, 0.5203195108571141, 0.2385925700987868 }, // 36
    { 0.6122591435332746, -0.7298261625822404, 0.30412581865139676, -0.3715570585562702, -0.605115708242251, -0.7041167033066971, -0.697914101732379, -0.3181017951049002, 0.6416596874933993 }, // 37
    { 0.9973442085185545, 0.02146808467072833, 0.06959634383405933, -0.06488928849036933, -0.17202315667039622, 0.9829534138545762, 0.03307430987506465, -0.9848589517843267, -0.17017325029676503 }, // 38
    { 0.5688559168945051, -0.00010909553364374814, 0.8224371914695229, 0.7062823550938879, -0.5123006335848451, -0.4885829466033353, 0.4213883964908678, 0.8588061765769567, -0.2913481943931081 }, // 39
    { 0.4742161518967012, -0.7286646634329602, 0.4941324210618201, -0.8797553105309852, -0.37057594341136146, 0.2978322745393947, -0.033906265981596934, -0.5759524966773826, -0.8167797051214452 }, // 40
    { 0.7838961697770831, -0.6181959641068461, 0.05779744778816405, 0.539764257912216, 0.7245166824056818, 0.428637519118823, -0.3068571995070236, -0.3048103129453982, 0.9016259380878721 }, // 41
    { 0.806076259720871, 0.11532805610118715, 0.5804657638399808, 0.5902809335947043, -0.22717573833603155, -0.7745705928745573, 0.04253801768976826, 0.9670008393933276, -0.25119692208230765 }, // 42
    { 0.9638373745377021, 0.2545268790332554, -0.07895304486756662, -0.17728286799560827, 0.833605847166709, 0.5231367663285819, 0.19896808829438303, -0.4902217451511753, 0.8485837262294244 }, // 43
    { 0.8233836621604912, -0.5631779438402755, -0.06978501600642899, 0.5209834145966677, 0.7989277986332182, -0.30048403333001994, -0.22497916926323372, -0.21105680785731434, -0.9512304648478759 }, // 44
    { 0.21741847644023632, -0.9757102646500305, -0.026808311378636533, 0.8015018771706964, 0.16278972221238944, 0.5754078963951251, 0.5570672733110911, 0.14659122005966393, -0.8174271020752649 }, // 45
    { 0.4149766441403691, 0.7843774392168638, 0.46102756714278237, 0.8590741815294417, -0.17091624901819333, -0.48247195405647253, 0.29964301334674465, -0.5962714722918968, 0.7447646580520161 }, // 46
    { 0.5198956016265197, 0.7428965756423289, -0.4216790738325781, 0.8428860022310857, -0.36595222937684657, 0.39448973758136524, 0.13875067802464103, -0.5605208682226002, -0.8164340791727674 }, // 47
    { 0.06148440471546114, 0.20209643896097132, -0.9774337304063533, 0.45686621324280885, -0.8763723941390729, -0.15246209361059485, 0.8874079846237366, 0.4371824060392227, 0.1462142697406595 }, // 48
    { 0.885656114732451, -0.11445099665317253, -0.4500157950584793, 0.13931403686698343, -0.859006173207891, 0.4926459108960104, 0.4429501614954491, 0.4990083804464916, 0.7448394395272884 }, // 49
};

enum RotationsEnum
{
    eRotationsOptimised = 0, // generate_rotations.m's sequence: 3 orthonormal axes per iteration
    eRotationsRandom,        // colour_transfer_IDT.m: R1 = [I; B] (6 axes), then R1 * Q_i, Q_i random orthogonal
};

enum StatusEnum
{
    eStatusOK = 0,
    eStatusAborted,
    eStatusInvalid, // bad parameters, no samples, or a zero total weight
};

struct Params
{
    int iterations = 10;          // colour_transfer_IDT.m's demo uses 10
    RotationsEnum rotations = eRotationsOptimised;
    std::uint64_t seed = 0;       // eRotationsRandom only
    double relaxation = 1.;       // pdf_transfer.m's optional argument
    int bins = 300;               // pdf_transfer.m
    double damping = 1e-6;        // pdf_transfer1D, added to each bin's weight
    bool matlabOffset = false;    // true: pdf_transfer.m's "- 1", one bin too low per projection
};

static const int kMaxProjections = 6;

// SplitMix64 (Steele, Lea and Flood, OOPSLA 2014), as pitie.py's SplitMix64.
class SplitMix64
{
public:
    explicit SplitMix64(std::uint64_t seed) : _state(seed) {}
    std::uint64_t nextU64()
    {
        _state += 0x9E3779B97F4A7C15ULL;
        std::uint64_t z = _state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;

        return z ^ (z >> 31);
    }
    // in (0, 1], for Box-Muller: ((x >> 11) + 1) 2^-53
    double uniform() { return double((nextU64() >> 11) + 1) * (1. / 9007199254740992.); }
    // in [0, 1), as MatchGrade.md section 6.4: floor(x / 2^11) 2^-53
    double uniform01() { return double(nextU64() >> 11) * (1. / 9007199254740992.); }
    // Box-Muller, cosine branch
    double normal()
    {
        const double u1 = uniform();
        const double u2 = uniform();

        return std::sqrt(-2. * std::log(u1)) * std::cos(2. * OFXS_PI * u2);
    }

private:
    std::uint64_t _state;
};

// Linear interpolation of (xp, fp) at x, xp increasing, clamped at the ends
// (numpy.interp's formula, as pitie.py's interp()).
inline double
interp(double x,
       const double* xp,
       const double* fp,
       int n)
{
    if ( !(x > xp[0]) ) {
        return fp[0];
    }
    if (x >= xp[n - 1]) {
        return fp[n - 1];
    }
    int j = int(std::upper_bound(xp, xp + n, x) - xp) - 1;
    j = std::min(std::max(j, 0), n - 2);
    const double slope = (fp[j + 1] - fp[j]) / (xp[j + 1] - xp[j]);

    return slope * (x - xp[j]) + fp[j];
}

// One IDT iteration.
struct Step
{
    int nproj = 0;
    double R[kMaxProjections][3] = {};
    double Pinv[3][kMaxProjections] = {};
    double relaxation = 1.;
    double offset = 0.;
    int bins = 0;
    double lo[kMaxProjections] = {};
    double hi[kMaxProjections] = {};
    std::vector<double> u; // nproj * bins bin centres
    std::vector<double> f; // nproj * bins: the 1D maps, 0-based bin coordinates

    double project(int p, const double* x) const { return (R[p][0] * x[0] + R[p][1] * x[1]) + R[p][2] * x[2]; }

    // The moved projection: pdf_transfer.m's mapping inside [lo, hi], a
    // translation outside (ours: interp1 would give NaN there).
    double map1d(int p, double v) const
    {
        const double d0 = lo[p], d1 = hi[p];
        const double vc = std::min(std::max(v, d0), d1);
        const double g = (interp(vc, &u[p * bins], &f[p * bins], bins) - offset) / (bins - 1) * (d1 - d0) + d0;

        return g + (v - vc);
    }

    void apply(double* x) const
    {
        double d[3] = {0., 0., 0.};
        for (int p = 0; p < nproj; ++p) {
            const double v = project(p, x);
            const double m = map1d(p, v) - v;
            for (int a = 0; a < 3; ++a) {
                d[a] = d[a] + Pinv[a][p] * m;
            }
        }
        for (int a = 0; a < 3; ++a) {
            x[a] = relaxation * d[a] + x[a];
        }
    }
};

// The fitted map of colours: the sequence of steps.
struct Transport
{
    std::vector<Step> steps;

    void apply(double* rgb) const
    {
        for (const Step& s : steps) {
            s.apply(rgb);
        }
    }
};

// (R^T R)^-1 R^T, as pitie.py's pinv_rows().
inline bool
pinvRows(const double R[][3],
         int P,
         double out[3][kMaxProjections])
{
    double G[3][3];
    for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 3; ++b) {
            double s = 0.;
            for (int p = 0; p < P; ++p) {
                s += R[p][a] * R[p][b];
            }
            G[a][b] = s;
        }
    }
    const double c00 = G[1][1] * G[2][2] - G[1][2] * G[2][1];
    const double c01 = G[1][2] * G[2][0] - G[1][0] * G[2][2];
    const double c02 = G[1][0] * G[2][1] - G[1][1] * G[2][0];
    const double det = G[0][0] * c00 + G[0][1] * c01 + G[0][2] * c02;
    if ( !(std::abs(det) > 0.) || !std::isfinite(det) ) {
        return false;
    }
    const double inv[3][3] = {
        { c00 / det, (G[0][2] * G[2][1] - G[0][1] * G[2][2]) / det, (G[0][1] * G[1][2] - G[0][2] * G[1][1]) / det },
        { c01 / det, (G[0][0] * G[2][2] - G[0][2] * G[2][0]) / det, (G[0][2] * G[1][0] - G[0][0] * G[1][2]) / det },
        { c02 / det, (G[0][1] * G[2][0] - G[0][0] * G[2][1]) / det, (G[0][0] * G[1][1] - G[0][1] * G[1][0]) / det },
    };
    for (int a = 0; a < 3; ++a) {
        for (int p = 0; p < P; ++p) {
            out[a][p] = inv[a][0] * R[p][0] + inv[a][1] * R[p][1] + inv[a][2] * R[p][2];
        }
    }

    return true;
}

// Orthonormal rows by Gram-Schmidt (pitie.py's gram_schmidt3()).
inline void
gramSchmidt3(double Q[3][3])
{
    for (int j = 0; j < 3; ++j) {
        for (int k = 0; k < j; ++k) {
            const double d = Q[j][0] * Q[k][0] + Q[j][1] * Q[k][1] + Q[j][2] * Q[k][2];
            for (int c = 0; c < 3; ++c) {
                Q[j][c] = Q[j][c] - d * Q[k][c];
            }
        }
        const double nrm = std::sqrt(Q[j][0] * Q[j][0] + Q[j][1] * Q[j][1] + Q[j][2] * Q[j][2]);
        for (int c = 0; c < 3; ++c) {
            Q[j][c] = Q[j][c] / nrm;
        }
    }
}

// The projections of every iteration (pitie.py's random_rotations() and the
// optimised table). Returns the number of axes per iteration (3 or 6), or 0
// if the count exceeds the optimised table.
inline int
makeRotations(const Params& params,
              std::vector<double>* rot) // iterations * nproj * 3
{
    rot->clear();
    if (params.rotations == eRotationsOptimised) {
        if (params.iterations > kOptimisedRotationCount) {
            return 0;
        }
        rot->assign(kOptimisedRotations[0], kOptimisedRotations[0] + 9 * params.iterations);

        return 3;
    }
    static const double R1[6][3] = {
        { 1., 0., 0. }, { 0., 1., 0. }, { 0., 0., 1. },
        { 2. / 3., 2. / 3., -1. / 3. }, { 2. / 3., -1. / 3., 2. / 3. }, { -1. / 3., 2. / 3., 2. / 3. },
    };
    SplitMix64 rng(params.seed);
    rot->resize(std::size_t(params.iterations) * 18);
    for (int i = 0; i < params.iterations; ++i) {
        double* R = &(*rot)[std::size_t(i) * 18];
        if (i == 0) {
            for (int p = 0; p < 6; ++p) {
                for (int k = 0; k < 3; ++k) {
                    R[p * 3 + k] = R1[p][k];
                }
            }
            continue;
        }
        double Q[3][3];
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                Q[r][c] = rng.normal();
            }
        }
        gramSchmidt3(Q);
        for (int p = 0; p < 6; ++p) {
            for (int k = 0; k < 3; ++k) {
                R[p * 3 + k] = (R1[p][0] * Q[0][k] + R1[p][1] * Q[1][k]) + R1[p][2] * Q[2][k];
            }
        }
    }

    return 6;
}

// pdf_transfer1D of pdf_transfer.m, as pitie.py's pdf_transfer1d().
// pX, pY: bins histogram values; f: output (bins); work: 2 * bins.
inline void
pdfTransfer1D(const double* pX,
              const double* pY,
              int nb,
              double damping,
              double* f,
              double* work)
{
    double* PX = work;
    double* PY = work + nb;
    double sx = 0., sy = 0.;
    for (int k = 0; k < nb; ++k) {
        sx += pX[k] + damping;
        sy += pY[k] + damping;
        PX[k] = sx;
        PY[k] = sy;
    }
    const double tx = PX[nb - 1], ty = PY[nb - 1];
    for (int k = 0; k < nb; ++k) {
        PX[k] = PX[k] / tx;
        PY[k] = PY[k] / ty;
    }
    for (int k = 0; k < nb; ++k) {
        const double x = PX[k];
        double v;
        if ( !(x > PY[0]) ) {
            v = 0.; // f(PX <= PY(1)) = 0
        } else if (x >= PY[nb - 1]) {
            v = nb - 1.; // f(PX >= PY(end)) = nbins - 1
        } else {
            // interp1(PY, 0:nbins-1, PX)
            int j = int(std::upper_bound(PY, PY + nb, x) - PY) - 1;
            j = std::min(std::max(j, 0), nb - 2);
            const double slope = (double(j + 1) - double(j)) / (PY[j + 1] - PY[j]);
            v = slope * (x - PY[j]) + double(j);
        }
        f[k] = v;
    }
}

// The IDT on weighted samples (pdf_transfer.m; pitie.py's idt()).
// src: n0 * 3 colours (interleaved), moved in place; srcW: n0 weights or
// nullptr (1 each); tgt, tgtW: likewise for the Target, read only. The range
// of each projection spans every Source sample and the Target samples of
// positive weight, -/+ DBL_EPSILON as in pdf_transfer.m. Samples must be
// finite.
// abort() is called before each projection and every 65536 samples; when it
// returns true, the function returns eStatusAborted (src is then partly moved).
template <class AbortFn>
StatusEnum
idt(double* src,
    const double* srcW,
    std::size_t n0,
    const double* tgt,
    const double* tgtW,
    std::size_t n1,
    const Params& params,
    Transport* transport,
    AbortFn abort)
{
    transport->steps.clear();
    if ( (n0 == 0) || (n1 == 0) || (params.iterations < 0) || (params.bins < 2) ||
         !(params.relaxation >= 0.) || !(params.damping >= 0.) ) {
        return eStatusInvalid;
    }
    std::vector<double> rot;
    const int P = makeRotations(params, &rot);
    if (P == 0) {
        return eStatusInvalid;
    }
    const int nb = params.bins;
    const double eps = std::numeric_limits<double>::epsilon();
    std::vector<double> delta(n0 * 3);
    std::vector<double> edges(nb - 1), p0(nb), p1(nb), work(2 * nb);
    const std::size_t kCheck = 65536;
    transport->steps.reserve(params.iterations);
    for (int it = 0; it < params.iterations; ++it) {
        Step st;
        st.nproj = P;
        st.bins = nb;
        st.relaxation = params.relaxation;
        st.offset = params.matlabOffset ? 1. : 0.;
        for (int p = 0; p < P; ++p) {
            for (int k = 0; k < 3; ++k) {
                st.R[p][k] = rot[(std::size_t(it) * P + p) * 3 + k];
            }
        }
        if ( !pinvRows(st.R, P, st.Pinv) ) {
            return eStatusInvalid;
        }
        st.u.resize(std::size_t(P) * nb);
        st.f.resize(std::size_t(P) * nb);
        std::fill(delta.begin(), delta.end(), 0.);
        for (int p = 0; p < P; ++p) {
            if ( abort() ) {
                return eStatusAborted;
            }
            // the data range
            double mn = std::numeric_limits<double>::infinity(), mx = -mn;
            for (std::size_t i = 0; i < n0; ++i) {
                const double v = st.project(p, &src[i * 3]);
                mn = std::min(mn, v);
                mx = std::max(mx, v);
            }
            for (std::size_t i = 0; i < n1; ++i) {
                if ( tgtW && !(tgtW[i] > 0.) ) {
                    continue;
                }
                const double v = st.project(p, &tgt[i * 3]);
                mn = std::min(mn, v);
                mx = std::max(mx, v);
            }
            if ( !(mx > -std::numeric_limits<double>::infinity()) ) {
                return eStatusInvalid; // no Target sample of positive weight
            }
            const double d0 = mn - eps, d1 = mx + eps;
            st.lo[p] = d0;
            st.hi[p] = d1;
            double* u = &st.u[std::size_t(p) * nb];
            for (int k = 0; k < nb; ++k) {
                u[k] = double(k) / (nb - 1) * (d1 - d0) + d0;
            }
            // MATLAB hist(): edges at u(k) + (u(k+1) - u(k))/2, "( ]" bins
            for (int k = 0; k < nb - 1; ++k) {
                edges[k] = u[k] + (u[k + 1] - u[k]) / 2.;
            }
            std::fill(p0.begin(), p0.end(), 0.);
            std::fill(p1.begin(), p1.end(), 0.);
            for (std::size_t i = 0; i < n0; ++i) {
                if ( ( (i + 1) % kCheck == 0 ) && abort() ) {
                    return eStatusAborted;
                }
                const double v = st.project(p, &src[i * 3]);
                const int b = int(std::lower_bound(edges.begin(), edges.end(), v) - edges.begin());
                p0[b] += srcW ? srcW[i] : 1.;
            }
            for (std::size_t i = 0; i < n1; ++i) {
                if ( ( (i + 1) % kCheck == 0 ) && abort() ) {
                    return eStatusAborted;
                }
                const double v = st.project(p, &tgt[i * 3]);
                const int b = int(std::lower_bound(edges.begin(), edges.end(), v) - edges.begin());
                p1[b] += tgtW ? tgtW[i] : 1.;
            }
            pdfTransfer1D(&p0[0], &p1[0], nb, params.damping, &st.f[std::size_t(p) * nb], &work[0]);
            // the displacement along this axis
            for (std::size_t i = 0; i < n0; ++i) {
                const double v = st.project(p, &src[i * 3]);
                const double m = st.map1d(p, v) - v;
                for (int a = 0; a < 3; ++a) {
                    delta[i * 3 + a] = delta[i * 3 + a] + st.Pinv[a][p] * m;
                }
            }
        }
        for (std::size_t i = 0; i < n0 * 3; ++i) {
            src[i] = st.relaxation * delta[i] + src[i];
        }
        transport->steps.push_back(std::move(st));
    }

    return eStatusOK;
}

inline StatusEnum
idt(double* src,
    const double* srcW,
    std::size_t n0,
    const double* tgt,
    const double* tgtW,
    std::size_t n1,
    const Params& params,
    Transport* transport)
{
    return idt(src, srcW, n0, tgt, tgtW, n1, params, transport, [] { return false; });
}

// The fixed pseudo-random subset of MatchGrade.md, section 12.1 (pitie.py's
// subset_indices()): when count > maxCount, the first maxCount entries of a
// partial Fisher-Yates shuffle of 0 .. count - 1 (maxCount 2^18 by default), step m swapping entry m with
// entry m + floor(u (count - m)), u the next uniform01() of SplitMix64(seed)
// (seed 0 for the Source, 1 for the Target); otherwise every index, in order.
// out: the kept indices, in shuffle order. Memory: count indices.
inline void
subsetIndices(std::size_t count,
              std::uint64_t seed,
              std::vector<std::size_t>* out,
              std::size_t maxCount = std::size_t(1) << 18)
{
    out->resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        (*out)[i] = i;
    }
    if (count <= maxCount) {
        return;
    }
    SplitMix64 rng(seed);
    for (std::size_t m = 0; m < maxCount; ++m) {
        const double u = rng.uniform01();
        const std::size_t j = m + std::size_t( std::floor( u * double(count - m) ) );
        std::swap( (*out)[m], (*out)[j] );
    }
    out->resize(maxCount);
}

// The Cineon conversions of MatchGrade's log pre-LUT (black 95, white 685,
// density 0.002 per code value, negative gamma 0.6). The same formulas as
// cineonLin() and cineonCode() of MatchGradeCore.cpp: this header stays
// standalone (tests/test_pitie.cpp builds it alone), so it keeps its own copy.
inline double
cineonLog2Lin(double c)
{
    const double off = std::pow(10., (95. - 685.) * (0.002 / 0.6));

    return (std::pow(10., (1023. * c - 685.) * (0.002 / 0.6)) - off) / (1. - off);
}

inline double
cineonLin2Log(double x)
{
    const double off = std::pow(10., (95. - 685.) * (0.002 / 0.6));

    return (std::log10( std::max(x * (1. - off) + off, 1e-6) ) / (0.002 / 0.6) + 685.) / 1023.;
}

// The working space of the transfer (pitie.py's encode(), decode()). The
// MATLAB code assumes display values in [0, 1]; on scene-linear plates its
// 300 bins are coarser than the shadows, so the transfer runs on ACEScct
// (Academy S-2016-001: linear below 2^-7, log2 above, defined for all reals).
enum SpaceEnum
{
    eSpaceLinear = 0,
    eSpaceACEScct,
};

inline double
encode(double x,
       SpaceEnum space)
{
    if (space == eSpaceLinear) {
        return x;
    }
    if (x <= 0.0078125) {
        return 10.5402377416545 * x + 0.0729055341958355;
    }

    return (std::log2(x) + 9.72) / 17.52;
}

inline double
decode(double y,
       SpaceEnum space)
{
    if (space == eSpaceLinear) {
        return y;
    }
    if (y <= 0.155251141552511) {
        return (y - 0.0729055341958355) / 10.5402377416545;
    }

    // Capped at 65504, the largest half-float value (S-2016-001).
    return std::min(std::pow(2., y * 17.52 - 9.72), 65504.);
}

// Bakes a Transport into the n^3 nodes of a 3D LUT over the stored domain
// [lo, hi], in the pre-LUT's units: linear values with isLog false, Cineon
// log code with isLog true (MatchGrade.md 12.1, 12.5; pitie.py's bake_lut()).
// Node i of a channel sits at lo + t (hi - lo) with t = i / (n - 1) (exactly 1
// for the last), in linear values, or at cineonLog2Lin() of it. Each node is
// encoded to `space`, moved, and decoded. out: n^3 * 3
// graded colours in linear values, red fastest (index (b n + g) n + r).
template <class AbortFn>
StatusEnum
bakeLut(const Transport& transport,
        const double lo[3],
        const double hi[3],
        int n,
        bool isLog,
        SpaceEnum space, // the space the Transport was fitted in
        double* out,
        AbortFn abort)
{
    if (n < 2) {
        return eStatusInvalid;
    }
    std::vector<double> axis(std::size_t(n) * 3);
    for (int c = 0; c < 3; ++c) {
        const double a = lo[c];
        const double b = hi[c];
        for (int i = 0; i < n; ++i) {
            const double t = (i == n - 1) ? 1. : double(i) / (n - 1);
            const double v = a + t * (b - a);
            axis[c * n + i] = isLog ? cineonLog2Lin(v) : v;
        }
    }
    for (int k = 0; k < n; ++k) {
        if ( abort() ) {
            return eStatusAborted;
        }
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                double* y = &out[ ( (std::size_t(k) * n + j) * n + i ) * 3 ];
                y[0] = encode(axis[i], space);
                y[1] = encode(axis[n + j], space);
                y[2] = encode(axis[2 * n + k], space);
                transport.apply(y);
                for (int c = 0; c < 3; ++c) {
                    y[c] = decode(y[c], space);
                }
            }
        }
    }

    return eStatusOK;
}
// ---------------------------------------------------------------------------
// Regraining (regrain.m of https://github.com/frcs/colour-transfer, GPL-2.0,
// (c) F. Pitie 2007; CVIU 2007, Section 6), as pitie.py's regrain().
// Images are interleaved RGB, row-major, rows from the top (MATLAB's first
// index is the row). The constants of regrain.m assume values in [0, 1]: pass
// sRGB-encoded values clipped to [0, 1] (srgbEncodeClipped()).
// Memory: about 8 doubles per full-resolution pixel (the solution, its next
// Jacobi iterate, psi and phi), plus a third of that for the coarser levels.
// ---------------------------------------------------------------------------

inline float
srgbEncodeClipped(float x)
{
    const double v = std::min(std::max(double(x), 0.), 1.);

    return float( (v <= 0.0031308) ? 12.92 * v : 1.055 * std::pow(v, 1. / 2.4) - 0.055 );
}

inline float
srgbDecode(float v)
{
    const double d = v;

    return float( (d <= 0.04045) ? d / 12.92 : std::pow( (d + 0.055) / 1.055, 2.4 ) );
}

// The taps of MATLAB's imresize(..., 'bilinear') along one axis, from its
// documented behaviour (pitie.py's _resize_weights()): output pixel x
// (1-based) maps to u = x/s + 0.5 (1 - 1/s), s = nOut/nIn; triangle kernel,
// widened to 2/s and scaled by s when shrinking (antialiasing); weights
// normalised; indices mirrored at the borders.
struct ResizeTaps
{
    int nOut = 0;
    int P = 0;
    std::vector<int> idx;  // nOut * P
    std::vector<double> w; // nOut * P
};

inline ResizeTaps
resizeTaps(int nIn,
           int nOut)
{
    ResizeTaps t;
    const double s = double(nOut) / double(nIn);
    const bool aa = s < 1.;
    const double width = aa ? 2. / s : 2.;
    t.nOut = nOut;
    t.P = int( std::ceil(width) ) + 2;
    t.idx.resize(std::size_t(nOut) * t.P);
    t.w.resize(std::size_t(nOut) * t.P);
    const long n2 = 2L * nIn;
    for (int o = 0; o < nOut; ++o) {
        const double u = double(o + 1) / s + 0.5 * (1. - 1. / s);
        const double left = std::floor(u - width / 2.);
        double sum = 0.;
        for (int p = 0; p < t.P; ++p) {
            const double ind = left + p;
            double d = u - ind;
            if (aa) {
                d = s * d;
            }
            double k = std::max(0., 1. - std::abs(d));
            if (aa) {
                k = s * k;
            }
            t.w[std::size_t(o) * t.P + p] = k;
            sum += k;
            // aux = [1:n, n:-1:1]; ind = aux(mod(ind - 1, 2n) + 1), 0-based here
            long m = ( long(ind) - 1 ) % n2;
            if (m < 0) {
                m += n2;
            }
            t.idx[std::size_t(o) * t.P + p] = int( (m < nIn) ? m : (n2 - 1 - m) );
        }
        for (int p = 0; p < t.P; ++p) {
            t.w[std::size_t(o) * t.P + p] /= sum;
        }
    }

    return t;
}

// in (h, w, 3) to out (ho, wo, 3): along the rows first, then the columns.
template <class T>
void
resizeBilinear(const T* in,
               int h,
               int w,
               int ho,
               int wo,
               double* out)
{
    const ResizeTaps tr = resizeTaps(h, ho);
    const ResizeTaps tc = resizeTaps(w, wo);
    std::vector<double> tmp(std::size_t(ho) * w * 3, 0.);
    for (int r = 0; r < ho; ++r) {
        double* dst = &tmp[std::size_t(r) * w * 3];
        for (int p = 0; p < tr.P; ++p) {
            const double k = tr.w[std::size_t(r) * tr.P + p];
            const T* src = &in[std::size_t(tr.idx[std::size_t(r) * tr.P + p]) * w * 3];
            for (int i = 0; i < w * 3; ++i) {
                dst[i] += k * double(src[i]);
            }
        }
    }
    for (int r = 0; r < ho; ++r) {
        for (int c = 0; c < wo; ++c) {
            double acc[3] = {0., 0., 0.};
            for (int p = 0; p < tc.P; ++p) {
                const double k = tc.w[std::size_t(c) * tc.P + p];
                const double* src = &tmp[( std::size_t(r) * w + tc.idx[std::size_t(c) * tc.P + p] ) * 3];
                for (int a = 0; a < 3; ++a) {
                    acc[a] += k * src[a];
                }
            }
            for (int a = 0; a < 3; ++a) {
                out[( std::size_t(r) * wo + c ) * 3 + a] = acc[a];
            }
        }
    }
}

// solve() of regrain.m: nbits relaxed Jacobi iterations at pyramid level
// `level`, on IRR (h, w, 3), in place.
template <class T, class AbortFn>
StatusEnum
regrainSolve(double* IRR,
             const T* I0,
             const T* IR,
             int h,
             int w,
             int nbits,
             double smoothness,
             int level,
             AbortFn abort)
{
    const std::size_t n = std::size_t(h) * w;
    const double meps = std::numeric_limits<double>::epsilon();
    std::vector<double> psi(n), phi(n);
    auto at = [w](int y, int x) { return std::size_t(y) * w + x; };
    const double hl = std::pow(2., -level);
    for (int y = 0; y < h; ++y) {
        const int yp = std::min(y + 1, h - 1), ym = std::max(y - 1, 0);
        for (int x = 0; x < w; ++x) {
            const int xp = std::min(x + 1, w - 1), xm = std::max(x - 1, 0);
            double s = 0.;
            for (int a = 0; a < 3; ++a) {
                const double gx = double(I0[at(y, xp) * 3 + a]) - double(I0[at(y, xm) * 3 + a]);
                const double gy = double(I0[at(yp, x) * 3 + a]) - double(I0[at(ym, x) * 3 + a]);
                s = s + (gx * gx + gy * gy);
            }
            const double dI = std::sqrt(s);
            psi[at(y, x)] = std::min(256. * dI / 5., 1.);
            phi[at(y, x)] = 30. / (1. + 10. * dI / std::max(smoothness, meps)) * hl;
        }
    }
    std::vector<double> next(n * 3);
    const double rho = 1. / 5.;
    for (int it = 0; it < nbits; ++it) {
        if ( abort() ) {
            return eStatusAborted;
        }
        for (int y = 0; y < h; ++y) {
            // neighbours in regrain.m's order: right, down, left, up (edges repeated)
            const int ys[4] = { y, std::min(y + 1, h - 1), y, std::max(y - 1, 0) };
            for (int x = 0; x < w; ++x) {
                const int xs[4] = { std::min(x + 1, w - 1), x, std::max(x - 1, 0), x };
                const std::size_t c = at(y, x);
                double ph[4];
                for (int k = 0; k < 4; ++k) {
                    ph[k] = (phi[at(ys[k], xs[k])] + phi[c]) / 2.;
                }
                const double den = psi[c] + ph[0] + ph[1] + ph[2] + ph[3];
                for (int a = 0; a < 3; ++a) {
                    double num = psi[c] * double(IR[c * 3 + a]);
                    for (int k = 0; k < 4; ++k) {
                        const std::size_t q = at(ys[k], xs[k]);
                        num = num + ph[k] * ( ( IRR[q * 3 + a] - double(I0[q * 3 + a]) ) + double(I0[c * 3 + a]) );
                    }
                    next[c * 3 + a] = num / (den + meps) * (1. - rho) + rho * IRR[c * 3 + a];
                }
            }
        }
        std::copy(next.begin(), next.end(), IRR);
    }

    return eStatusOK;
}

// regrain_rec of regrain.m.
template <class T, class AbortFn>
StatusEnum
regrainRec(double* IRR,
           const T* I0,
           const T* IR,
           int h,
           int w,
           const int* nbits,
           int nlevels,
           double smoothness,
           int level,
           AbortFn abort)
{
    const int h2 = (h + 1) / 2, w2 = (w + 1) / 2;
    if ( (nlevels > 1) && (w2 > 20) && (h2 > 20) ) {
        const std::size_t n2 = std::size_t(h2) * w2 * 3;
        std::vector<double> I02(n2), IR2(n2), IRR2(n2);
        resizeBilinear(I0, h, w, h2, w2, I02.data());
        resizeBilinear(IR, h, w, h2, w2, IR2.data());
        resizeBilinear(IRR, h, w, h2, w2, IRR2.data());
        const StatusEnum st = regrainRec(IRR2.data(), I02.data(), IR2.data(), h2, w2, nbits + 1, nlevels - 1,
                                         smoothness, level + 1, abort);
        if (st != eStatusOK) {
            return st;
        }
        resizeBilinear(IRR2.data(), h2, w2, h, w, IRR);
    }

    return regrainSolve(IRR, I0, IR, h, w, nbits[0], smoothness, level, abort);
}

// regrain.m: out keeps the colours of IR (the graded frame) and the
// gradients of I0 (the original frame). Smoothness 0 returns IR exactly, a
// plug-in choice (MatchGrade.md 12.7): regrain.m's weighting degenerates there
// and would leave exactly flat areas of I0 at their border's colour. At any
// other smoothness, exactly flat areas (zero gradient) take their colour from
// their border by diffusion, not from IR. I0, IR:
// (height, width, 3), values in [0, 1]; out: (height, width, 3), may be
// float or double. Starts from I0, coarse to fine, with regrain.m's
// iterations [4 16 32 64 64 64] from the full level down.
template <class T, class U, class AbortFn>
StatusEnum
regrain(const T* I0,
        const T* IR,
        int width,
        int height,
        double smoothness,
        U* out,
        AbortFn abort)
{
    if ( (width < 1) || (height < 1) || !(smoothness >= 0.) ) {
        return eStatusInvalid;
    }
    static const int kNbits[6] = { 4, 16, 32, 64, 64, 64 };
    const std::size_t n = std::size_t(width) * height * 3;
    if (smoothness == 0.) {
        for (std::size_t i = 0; i < n; ++i) {
            out[i] = U(IR[i]);
        }

        return eStatusOK;
    }
    std::vector<double> IRR(n);
    for (std::size_t i = 0; i < n; ++i) {
        IRR[i] = double(I0[i]);
    }
    const StatusEnum st = regrainRec(IRR.data(), I0, IR, height, width, kNbits, 6, smoothness, 0, abort);
    if (st != eStatusOK) {
        return st;
    }
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = U(IRR[i]);
    }

    return eStatusOK;
}
} // namespace Pitie
} // namespace OFX

#endif // openfx_misc_pitie_h
