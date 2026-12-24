# shellcheck shell=bash
# The renders of the model plug-ins of Templates/ (the Templates bundle, -DBUILD_TEMPLATES=ON), sourced by
# rendertest.sh (see the format of its test list there). Without the bundle, rendertest.sh skips them.
# Their example processing inverts the colour, with (Un)premult by the reference rule (SupportExt #414): on pe.pfm
# (the colour (0.2, 0.4, 0.6)), black where the alpha is 0 or less (-inf included), (1 - c / a) a where it is in
# (0, 1), and 1 - c where it is 1 or more (+inf and NaN included); the alpha is the input's, even with A checked. On
# pefin's columns (-0.5, 0, 1e-8, 0.25, 0.5, 1, 1.5, 2), the means of the eight columns are (0.31875, 0.16875,
# 0.01875); on penan and peinf, 1 - c; on peninf, half of it.
_tpl_fin="-i Source=file:pe.pfm+pefin.alpha.pfm premult=1"
tests+=(
    "SimpleFilter unpremult, alpha edges|net.sf.openfx.SimpleFilter|filter|float|mean=0.31875,0.16875,0.01875,0.59375+tol=1e-6||$_tpl_fin"
    "SimpleFilter unpremult, alpha edges, A checked|net.sf.openfx.SimpleFilter|filter|float|mean=0.31875,0.16875,0.01875,0.59375+tol=1e-6||$_tpl_fin NatronOfxParamProcessA=1"
    "SimpleFilter unpremult, NaN alpha|net.sf.openfx.SimpleFilter|filter|float|mean=0.8,0.6,0.4,1+tol=1e-6||--nonfinite-inputs -i Source=file:pe.pfm+penan.alpha.pfm premult=1"
    "SimpleFilter unpremult, +inf alpha|net.sf.openfx.SimpleFilter|filter|float|mean=0.8,0.6,0.4,inf+tol=1e-6||--nonfinite-inputs -i Source=file:pe.pfm+peinf.alpha.pfm premult=1"
    "SimpleFilter unpremult, -inf alpha|net.sf.openfx.SimpleFilter|filter|float|mean=0.4,0.3,0.2,-inf+tol=1e-6||--nonfinite-inputs -i Source=file:pe.pfm+peninf.alpha.pfm premult=1"
    "MixableFilter unpremult, alpha edges, A checked|net.sf.openfx.MixableFilter|filter|float|mean=0.31875,0.16875,0.01875,0.59375+tol=1e-6||$_tpl_fin NatronOfxParamProcessA=1"
    "MixableFilter unpremult, -inf alpha|net.sf.openfx.MixableFilter|filter|float|mean=0.4,0.3,0.2,-inf+tol=1e-6||--nonfinite-inputs -i Source=file:pe.pfm+peninf.alpha.pfm premult=1"
    "MaskableFilter unpremult, alpha edges, A checked|net.sf.openfx.MaskableFilter|filter|float|mean=0.31875,0.16875,0.01875,0.59375+tol=1e-6||-i Mask=none $_tpl_fin NatronOfxParamProcessA=1"
    "MaskableFilter unpremult, -inf alpha|net.sf.openfx.MaskableFilter|filter|float|mean=0.4,0.3,0.2,-inf+tol=1e-6||--nonfinite-inputs -i Source=file:pe.pfm+peninf.alpha.pfm -i Mask=none premult=1"
)
