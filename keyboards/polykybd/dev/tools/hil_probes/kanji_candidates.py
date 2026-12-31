# SPDX-License-Identifier: GPL-2.0-only
"""Probe: what the kanji candidates cost the keyboard (cmd 55, protocol v62).

The rig cannot press keys, so no text waits and no key shows a candidate. The probe times
the two reports that make up the traffic, one at a time, with both halves connected:

* ``read``: op 0, the poll of the host every 20 ms while text waits.
* ``picture``: op 1, a report of picture strips, relayed to the other half. The reports are
  the 20 pictures (10 small, 10 large) of the candidates for one short sentence.

It also checks that a list without waiting text is refused.

Run it with::

    tier: debug   probe: kanji_candidates
"""
import base64
import statistics
import time

NAME = "probe: kanji candidates (cmd 55)"
MIN_PROTOCOL = 62

READ, PICTURE, SHOW = 0, 1, 2
REPEATS = 25
# Reports of PolyKybdHost's services/ime/pictures.py, each behind its length. Slots 580..599.
REPORTS = base64.b85decode((
    'HbjC3Ck`Di^rmze^CwN))Mo4lq#J0ao(?r2Z|vOmZjunm_X<jdEx=okRq6gE%`QH)0pb`cL;@8j4jm)u?{POt-@wU0^IZKmc3Cl#'
    'E84GL&!eu-4b=t_jT<2c97;Atf(0iI9WV5*F-0`PIuwo$ET4aP!e~EfOfeISh{&$EX5#0D*~JE;Mm)5E@j$7bZfX87!YV}q6(<fI'
    'BkAvPH%Z^X$w2d5{Wo@5F_SCWuV2rjuFnnC1`&-LAqN~vBSwM_C=DDO_>P`i@P5O}Gs2+cf~*5!sED*OqqZ=Y%k~>fHAjL8Di#+m'
    '?Tn!<xr3h0FpyaVoKA2-C|_tP)cnm%`8{?epQJQBHfYZ9u`^NhFM)LkTB0~ef(a}Z6*2JE0Mg=2$#=<VV^p@Uy0ubG><!FQ`&#(6'
    'M?N##ZUA+rFD9fs$N!6}PaRwRgQE*DNrDP16&5MZDUXZA1QJ~(HcdsV3b@z<kXikusy1lgbM?B~%#XZ&j=r^IUCm=d9!i1`Ckq`H'
    'xT8-hL}4b>(D_*zXbLk9=9$U{xoHV6OM(t44jm}?j%BfO`7+G=rFa1YiWx7C0euS*nOpCGpghFJeeFu@FfNl7MB|(`Oo9$44jnJ_'
    'rgRwdCr#VbX6y%~8)&AU4mBWe?A-Qlk`T%F3QC17z*~=1>Ha0nE<UsY;utnff(<7Q9WV5*F-0`PIuwo$ET4aP!e~EfOfeISh{&$E'
    'X5#0D*~JE;Mm)5E@j$7bZfX87!aPob0R{;>HSnUI_|+9G3hR|&sUuHnkqu}UrwJA?QG@kx$CzQnh2NXDRMfG8Ha!?O6w90Np$-UG'
    'mhdo60tyBRIw|#|v>eUzITcDF9iKBm5r`P;G{od<`~2t`*xX<Zxvyi+>vXf&<stGbP68GP5hEngDa?r*B3|A8Ekd`V7-813dU#1M'
    '9+Ac1V4uDsApdu<B-{f%Pl5pm2{|_OtWNcZyFkNmRV1yS;P+7^`d8LVHTtL=!Cy58uNZX}MTKf2e=x8Nzuop!jeHPN_F~3fsxeOj'
    '3I_@~D*HPnoypXRXw?$6lt~Pe8G<S=L&^O7f!QcPho?1WTJxvj^b&hwn=|n%PXZPQ5hEngDa?r*B3|A8Ekd`V7-813dU#1M9+Ac1'
    'V4uDsApdu<B-{fxP=W^r8#^$*f!7`yZ$&e2c&9n{GLytQ2xodva4-}kp@|G_>hjiJnq(17!r!f0+Tz>odM0~1QGx^$AR#m9$UJ=O'
    'FG2roV)r2S(vpA2JKM<12N>)EWu&i&kt9Q@t5H}mmmCc?eZa*9Wu&Y>aOfyff&&x~AR+Df5Za#NR>cm}rCx46Mu_gO{TuuBiA$O`'
    'sUKA`586g2QUVhb5FsG@`T@wJ*XHbhu$LI0#H^Y=(^(L*jFzSrRuSBRVJNLNQ-TB(ARsQazB#e%U1{Eos<A=k?_EXY!!+w|z$VgN'
    'khhMYm65Hs@Q9EsW~yn+wKU*A*ELjv2L%~DE`&IOF)F*v3A+;Rn2PfF<r_m>Bee|CIbjkZ@CD<8_`S5V6m%C+-YuT$>-g>}Re}cw'
    '4n8Bkia-XperqIxB0*nH-B=}~RLjxv<#7lfL2rolP*BrA5Cb$-0u=@hKP~-j-$^OmMGYtMaqZ^0BHRJ}IWUSLm<?d`F`}KH?xE*4'
    'Dq*WpgyOK&t>s)aR)Pcs4?ivKCiK%C+#sa?*RFiEE&wRJt5)Qld&FThaC~NKe#O?qWq>XC`&BW%l0BN`E>;2)0}wqY^12CyfS#n1'
    'zND^YMGLp|e;&`awONvB6~H(|@da_f7vQ(LY!fs&SAqou4?i;LR~J;{)v3NoQ8(95tI5R_j%p=M7Q_y12H;>6583Pkb(<68NavRW'
    'ulw}wf)0v`XD(L)6a)`DC;Rs_8&vNaT;TFj^L)k|k}h%~^U2@!v$bERiVr2wb^eAbxGuc;'
))


def _reports():
    at = 0
    while at < len(REPORTS):
        n = REPORTS[at]
        yield REPORTS[at + 1:at + 1 + n]
        at += 1 + n


def _send(raw, op, payload, times):
    start = time.perf_counter()
    reply = raw.send(bytes([0x50, 55, op]) + payload, attempts=1)
    times.append((time.perf_counter() - start) * 1000)
    return None if reply is None else bytes(reply[:3])


def _line(times):
    times = sorted(times)
    return (f"median {statistics.median(times):.2f} ms, 95 % {times[int(len(times) * 0.95)]:.2f} ms, "
            f"max {times[-1]:.2f} ms ({len(times)} reports)")


def probe(raw, log):
    ok = True
    read, picture, pages = [], [], []
    reports = list(_reports())
    for _ in range(REPEATS):
        start = time.perf_counter()
        for payload in reports:
            answer = _send(raw, PICTURE, payload, picture)
            if answer != b"P\x37.":
                log(f"picture refused: {answer!r}")
                ok = False
        pages.append((time.perf_counter() - start) * 1000)
        for _ in range(10):
            if _send(raw, READ, bytes([0, 1]), read) != b"P\x37.":
                log("read refused")
                ok = False
    log(f"read:    {_line(read)}")
    log(f"picture: {_line(picture)}")
    log(f"all 20 pictures: {len(reports)} reports, median {statistics.median(pages):.1f} ms")
    refused = _send(raw, SHOW, bytes([1, 1, 1]) + b"\xff" * 40, [])
    log(f"a list without text: {refused!r}")
    _send(raw, READ, bytes([0, 0]), [])
    return ok and refused == b"P\x37!"
