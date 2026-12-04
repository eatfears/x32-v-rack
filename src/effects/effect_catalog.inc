// Field order and OSC scales follow Patrick Maillot's reference.
// Each control specifies the original unit's limits and initial value.
const Parameters p_hall = {
    {"Pre delay", 0, 200, 20, false},
    {"Decay", 0.2, 5, 1.57, true},
    {"Size", 2, 100, 60, false},
    {"Damping", 1000, 20000, 5740, true},
    {"Diffuse", 1, 30, 25, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 83, true},
    {"Hi cut", 200, 20000, 7200, true},
    {"Bass multi", 0.5, 2, .95, true},
    {"Spread", 0, 50, 25, false},
    {"Shape", 0, 250, 50, false},
    {"Modspeed", 0, 100, 30, false}
};
const Parameters p_ambi = {
    {"Pre delay", 0, 200, 12, false},
    {"Decay", 0.2, 7.3, .85, true},
    {"Size", 2, 100, 40, false},
    {"Damping", 1000, 20000, 6000, true},
    {"Diffuse", 1, 30, 22, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 70, true},
    {"Hi cut", 200, 20000, 9000, true},
    {"Modulate", 0, 100, 15, false},
    {"Tail gain", 0, 100, 75, false}
};
const Parameters p_rplt = {
    {"Pre delay", 0, 200, 15, false},
    {"Decay", 0.3, 29, 1.8, true},
    {"Size", 4, 39, 28, false},
    {"Damping", 1000, 20000, 6500, true},
    {"Diffuse", 0, 100, 80, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 70, true},
    {"Hi cut", 200, 20000, 9000, true},
    {"Bass multi", 0.25, 4, 1, true},
    {"Spread", 0, 50, 25, false},
    {"Attack", 0, 100, 20, false},
    {"Spin", 0, 100, 20, false},
    {"Echo l", 0, 1200, 130, false},
    {"Echo r", 0, 1200, 170, false},
    {"Echo feed l", -100, 100, 12, false},
    {"Echo feed r", -100, 100, 12, false}
};
const Parameters p_room = {
    {"Pre delay", 0, 200, 10, false},
    {"Decay", 0.3, 29, 1.1, true},
    {"Size", 4, 76, 34, false},
    {"Damping", 1000, 20000, 5500, true},
    {"Diffuse", 0, 100, 75, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 70, true},
    {"Hi cut", 200, 20000, 8500, true},
    {"Bass multi", 0.25, 4, 1, true},
    {"Spread", 0, 50, 25, false},
    {"Shape", 0, 250, 40, false},
    {"Spin", 0, 100, 16, false},
    {"Echo l", 0, 1200, 70, false},
    {"Echo r", 0, 1200, 95, false},
    {"Echo feed l", -100, 100, 8, false},
    {"Echo feed r", -100, 100, 8, false}
};
const Parameters p_cham = {
    {"Pre delay", 0, 200, 14, false},
    {"Decay", 0.3, 29, 1.4, true},
    {"Size", 4, 76, 50, false},
    {"Damping", 1000, 20000, 6500, true},
    {"Diffuse", 0, 100, 80, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 65, true},
    {"Hi cut", 200, 20000, 9000, true},
    {"Bass multi", 0.25, 4, 1, true},
    {"Spread", 0, 50, 25, false},
    {"Shape", 0, 250, 50, false},
    {"Spin", 0, 100, 20, false},
    {"Refl. l", 0, 500, 35, false},
    {"Refl. r", 0, 500, 45, false},
    {"Refl. gain l", 0, 100, 18, false},
    {"Refl. gain r", 0, 100, 18, false}
};
const Parameters p_plat = {
    {"Pre delay", 0, 200, 20, false},
    {"Decay", 0.5, 10, 1.66, true},
    {"Size", 2, 100, 75, false},
    {"Damping", 1000, 20000, 6500, true},
    {"Diffuse", 1, 30, 24, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 70, true},
    {"Hi cut", 200, 20000, 8700, true},
    {"Bass multi", 0.5, 2, 1, true},
    {"Xover", 10, 500, 180, true},
    {"Mod", 0, 50, 20, false},
    {"Modspeed", 0, 100, 25, false}
};
const Parameters p_vrev = {
    {"Pre delay", 0, 120, 20, false},
    {"Decay", 0.4, 4.5, 1.8, true},
    {"Modulate", 0, 100, 28, false},
    {"Vintage", 0, 1, 1, false, "OFF ON"},
    {"Output", 0, 1, 0, false, "FRONT REAR"},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 65, true},
    {"Hi cut", 10000, 20000, 14000, true},
    {"Lo multiply", 0.5, 2, 1, true},
    {"Hi multiply", 0.25, 1, .7, true}
};
const Parameters p_vrm = {
    {"Revb delay", 0, 200, 20, false},
    {"Decay", 0.1, 20, 1.94, true},
    {"Size", 0, 100, 24, false},
    {"Density", 1, 30, 30, false},
    {"Er level", 0, 100, 22, false},
    {"Level", -12, 12, 0, false},
    {"Lo multiply", 0.1, 10, 1.10, true},
    {"Hi multiply", 0.1, 10, .69, true},
    {"Lo cut", 10, 500, 97, true},
    {"Hi cut", 200, 20000, 10400, true},
    {"Er left", 0, 200, 28, false},
    {"Er right", 0, 200, 34, false},
    {"Freeze", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_gate = {
    {"Pre-delay", 0, 200, 10, false},
    {"Decay", 140, 1000, 480, false},
    {"Attack", 0, 30, 4, false},
    {"Density", 1, 50, 28, false},
    {"Spread", 0, 100, 40, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 80, true},
    {"Hi shelf freq", 200, 20000, 6500, true},
    {"Hi shv gain", -30, 0, -9, false},
    {"Diffuse", 1, 30, 20, false}
};
const Parameters p_rvrs = {
    {"Pre-delay", 0, 200, 20, false},
    {"Decay", 140, 1000, 800, true},
    {"Rise", 0, 50, 28, false},
    {"Diffuse", 1, 30, 24, false},
    {"Spread", 0, 100, 30, false},
    {"Level", -12, 12, 0, false},
    {"Lo cut", 10, 500, 90, true},
    {"Hi shelf freq", 200, 20000, 8000, true},
    {"Hi shv gain", -30, 0, -12, false}
};
const Parameters p_dly = {
    {"Mix", 0, 100, 100, false},
    {"Time", 1, 3000, 395, false, "", true},
    {"Mode", 0, 2, 0, false, "ST X M"},
    {"Factor l", 0, 8, 4, false, "1/4 3/8 1/2 2/3 1 4/3 3/2 2 3"},
    {"Factor r", 0, 8, 4, false, "1/4 3/8 1/2 2/3 1 4/3 3/2 2 3"},
    {"Offset l/r", -100, 100, 13, false},
    {"Lo cut", 10, 500, 10, true},
    {"Hi cut", 200, 20000, 20000, true},
    {"Feed lo cut", 10, 500, 97, true},
    {"Feed left", 0, 100, 30, false},
    {"Feed right", 0, 100, 30, false},
    {"Feed hi cut", 200, 20000, 20000, true}
};
const Parameters p_3tap = {
    {"Time", 1, 3000, 400, false, "", true},
    {"Gain base", 0, 100, 60, false},
    {"Pan base", -100, 100, 0, false},
    {"Feedback", 0, 100, 30, false},
    {"Lo cut", 10, 500, 60, true},
    {"Hi cut", 200, 20000, 8000, true},
    {"Factora", 0, 8, 2, false, "1/4 3/8 1/2 2/3 1 4/3 3/2 2 3"},
    {"Gaina", 0, 100, 50, false},
    {"Pana", -100, 100, -75, false},
    {"Factorb", 0, 8, 6, false, "1/4 3/8 1/2 2/3 1 4/3 3/2 2 3"},
    {"Gainb", 0, 100, 50, false},
    {"Panb", -100, 100, 75, false},
    {"Cross feed", 0, 1, 0, false, "OFF ON"},
    {"Mono", 0, 1, 0, false, "OFF ON"},
    {"Dry", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_4tap = {
    {"Time", 1, 3000, 400, false, "", true},
    {"Gain base", 0, 100, 60, false},
    {"Feedback", 0, 100, 30, false},
    {"Lo cut", 10, 500, 60, true},
    {"Hi cut", 200, 20000, 8000, true},
    {"Spread", 0, 6, 4, false},
    {"Factora", 0, 8, 0, false, "1/4 3/8 1/2 2/3 1 4/3 3/2 2 3"},
    {"Gaina", 0, 100, 60, false},
    {"Factorb", 0, 8, 2, false, "1/4 3/8 1/2 2/3 1 4/3 3/2 2 3"},
    {"Gainb", 0, 100, 50, false},
    {"Factorc", 0, 8, 5, false, "1/4 3/8 1/2 2/3 1 4/3 3/2 2 3"},
    {"Gainc", 0, 100, 35, false},
    {"Cross feed", 0, 1, 0, false, "OFF ON"},
    {"Mono", 0, 1, 0, false, "OFF ON"},
    {"Dry", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_crs = {
    {"Speed", 0.05, 5, 2.62, true},
    {"Depth l", 0, 100, 15, false},
    {"Depth r", 0, 100, 15, false},
    {"Delay l", 0.5, 50, 19.9, true},
    {"Delay r", 0.5, 50, 19.9, true},
    {"Mix", 0, 100, 100, false},
    {"Lo cut", 10, 500, 97, true},
    {"Hi cut", 200, 20000, 15100, true},
    {"Phase", 0, 180, 120, false},
    {"Wave", 0, 100, 100, false},
    {"Spread", 0, 100, 85, false}
};
const Parameters p_flng = {
    {"Speed", 0.05, 5, .3, true},
    {"Depth l", 0, 100, 75, false},
    {"Depth r", 0, 100, 75, false},
    {"Delay l", 0.5, 20, 3, true},
    {"Delay r", 0.5, 20, 3, true},
    {"Mix", 0, 100, 60, false},
    {"Lo cut", 10, 500, 70, true},
    {"Hi cut", 200, 20000, 12000, true},
    {"Phase", 0, 180, 90, false},
    {"Feed lo cut", 10, 500, 70, true},
    {"Feed hi cut", 200, 20000, 8000, true},
    {"Feed", -90, 90, -60, false}
};
const Parameters p_phas = {
    {"Speed", 0.05, 5, 1, true},
    {"Depth", 0, 100, 65, false},
    {"Resonance", 0, 80, 50, false},
    {"Base", 0, 50, 20, false},
    {"Stages", 2, 12, 6, false, "", true},
    {"Mix", 0, 100, 60, false},
    {"Wave", -50, 50, 0, false},
    {"Phase", 0, 180, 90, false},
    {"Env. modulation", -100, 100, 0, false},
    {"Attack", 10, 1000, 20, true},
    {"Hold", 1, 2000, 50, true},
    {"Release", 10, 1000, 200, true}
};
const Parameters p_dimc = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Mode", 0, 1, 1, false, "M ST"},
    {"Dry", 0, 1, 1, false, "OFF ON"},
    {"Mode 1", 0, 1, 1, false, "OFF ON"},
    {"Mode 2", 0, 1, 0, false, "OFF ON"},
    {"Mode 3", 0, 1, 0, false, "OFF ON"},
    {"Mode 4", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_filt = {
    {"Speed", 0.05, 20, 1.2, true},
    {"Depth", 0, 100, 55, false},
    {"Resonance", 0, 100, 55, false},
    {"Base", 20, 15000, 500, true},
    {"Mode", 0, 3, 0, false, "LP HP BP NO"},
    {"Mix", 0, 100, 100, false},
    {"Wave", 0, 6, 0, false, "TRI SIN SAW SAW- RMP SQU RND"},
    {"Phase", 0, 180, 90, false},
    {"Env. modulation", -100, 100, 0, false},
    {"Attack", 10, 250, 20, true},
    {"Release", 10, 500, 200, true},
    {"Drive", 0, 100, 15, false},
    {"4 pole", 0, 1, 0, false, "2POL 4POL"},
    {"Sidechain", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_rota = {
    {"Lo speed", 0.1, 4, .8, true},
    {"Hi speed", 2, 10, 6.5, true},
    {"Accelerate", 0, 100, 50, false},
    {"Distance", 0, 100, 30, false},
    {"Balance", -100, 100, 0, false},
    {"Mix", 0, 100, 100, false},
    {"Stop", 0, 1, 0, false, "RUN STOP"},
    {"Slow", 0, 1, 0, false, "SLOW FAST"}
};
const Parameters p_pan = {
    {"Speed", 0.05, 5, 2, true},
    {"Phase", 0, 180, 180, false},
    {"Wave", -50, 50, 0, false},
    {"Depth", 0, 100, 65, false},
    {"Env speed", 0, 100, 0, false},
    {"Env depth", 0, 100, 0, false},
    {"Attack", 10, 1000, 20, true},
    {"Hold", 1, 2000, 50, true},
    {"Release", 10, 1000, 200, true}
};
const Parameters p_sub = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Range", 0, 2, 1, false, "LO MID HI"},
    {"Dry", 0, 100, 100, false},
    {"Octave -1", 0, 100, 50, false},
    {"Octave -2", 0, 100, 20, false},
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Range", 0, 2, 1, false, "LO MID HI"},
    {"Dry", 0, 100, 100, false},
    {"Octave -1", 0, 100, 50, false},
    {"Octave -2", 0, 100, 20, false}
};
const Parameters p_d_rv = {
    {"Time", 1, 3000, 320, false, "", true},
    {"Pattern", 0, 13, 6, false, "1/4 1/3 3/8 1/2 2/3 3/4 1 1/4X 1/3X 3/8X 1/2X 2/3X 3/4X 1X"},
    {"Feed hi cut", 1000, 20000, 8000, true},
    {"Feedback", 0, 100, 25, false},
    {"Cross feed", 0, 100, 30, false},
    {"Balance", -100, 100, 0, false},
    {"Pre delay", 0, 200, 20, false},
    {"Decay", 0.1, 5, 1.5, true},
    {"Size", 2, 100, 60, false},
    {"Damping", 1000, 20000, 6500, true},
    {"Lo cut", 10, 500, 80, true},
    {"Mix", 0, 100, 100, false}
};
const Parameters p_cr_r = {
    {"Speed", 0.05, 4, .6, true},
    {"Depth", 0, 100, 50, false},
    {"Delay", 0.5, 50, 12, true},
    {"Phase", 0, 180, 90, false},
    {"Wave", 0, 100, 80, false},
    {"Balance", -100, 100, 0, false},
    {"Pre delay", 0, 200, 18, false},
    {"Decay", 0.1, 5, 1.4, true},
    {"Size", 2, 100, 65, false},
    {"Damping", 1000, 20000, 6500, true},
    {"Lo cut", 10, 500, 80, true},
    {"Mix", 0, 100, 100, false}
};
const Parameters p_fl_r = {
    {"Speed", 0.05, 4, .35, true},
    {"Depth", 0, 100, 70, false},
    {"Delay", 0.5, 20, 3, true},
    {"Phase", 0, 180, 90, false},
    {"Feed", -90, 90, -55, false},
    {"Balance", -100, 100, 0, false},
    {"Pre delay", 0, 200, 18, false},
    {"Decay", 0.1, 5, 1.4, true},
    {"Size", 2, 100, 65, false},
    {"Damping", 1000, 20000, 6500, true},
    {"Lo cut", 10, 500, 80, true},
    {"Mix", 0, 100, 100, false}
};
const Parameters p_d_cr = {
    {"Time", 1, 3000, 300, false, "", true},
    {"Pattern", 0, 13, 6, false, "1/4 1/3 3/8 1/2 2/3 3/4 1 1/4X 1/3X 3/8X 1/2X 2/3X 3/4X 1X"},
    {"Feed hi cut", 1000, 20000, 8000, true},
    {"Feedback", 0, 100, 30, false},
    {"Cross feed", 0, 100, 40, false},
    {"Balance", -100, 100, 0, false},
    {"Speed", 0.05, 4, .6, true},
    {"Depth", 0, 100, 60, false},
    {"Delay", 0.5, 50, 14, true},
    {"Phase", 0, 180, 90, false},
    {"Wave", 0, 100, 80, false},
    {"Mix", 0, 100, 100, false}
};
const Parameters p_d_fl = {
    {"Time", 1, 3000, 300, false, "", true},
    {"Pattern", 0, 13, 6, false, "1/4 1/3 3/8 1/2 2/3 3/4 1 1/4X 1/3X 3/8X 1/2X 2/3X 3/4X 1X"},
    {"Feed hi cut", 1000, 20000, 8000, true},
    {"Feedback", 0, 100, 30, false},
    {"Cross feed", 0, 100, 40, false},
    {"Balance", -100, 100, 0, false},
    {"Speed", 0.05, 4, .35, true},
    {"Depth", 0, 100, 65, false},
    {"Delay", 0.5, 20, 3, true},
    {"Phase", 0, 180, 90, false},
    {"Feed", -90, 90, -50, false},
    {"Mix", 0, 100, 100, false}
};
const Parameters p_modd = {
    {"Time", 1, 3000, 330, false, "", true},
    {"Delay", 0, 3, 0, false, "1 1/2 2/3 3/2"},
    {"Feed", 0, 100, 30, false},
    {"Lo cut", 10, 500, 70, true},
    {"Hi cut", 200, 20000, 9000, true},
    {"Depth r", 0, 100, 30, false},
    {"Rate", 0.05, 10, .6, true},
    {"Par/serial", 0, 1, 0, false, "PAR SER"},
    {"Type", 0, 2, 1, false, "AMB CLUB HALL"},
    {"Decay", 1, 10, 2, false},
    {"Damping", 1000, 20000, 6000, true},
    {"Balance", -100, 100, 0, false},
    {"Mix", 0, 100, 100, false}
};
const Parameters p_geq = {
    {"20", -15, 15, 0, false},
    {"25", -15, 15, 0, false},
    {"31.5", -15, 15, 0, false},
    {"40", -15, 15, 0, false},
    {"50", -15, 15, 0, false},
    {"63", -15, 15, 0, false},
    {"80", -15, 15, 0, false},
    {"100", -15, 15, 0, false},
    {"125", -15, 15, 0, false},
    {"160", -15, 15, 0, false},
    {"200", -15, 15, 0, false},
    {"250", -15, 15, 0, false},
    {"315", -15, 15, 0, false},
    {"400", -15, 15, 0, false},
    {"500", -15, 15, 0, false},
    {"630", -15, 15, 0, false},
    {"800", -15, 15, 0, false},
    {"1k", -15, 15, 0, false},
    {"1k25", -15, 15, 0, false},
    {"1k6", -15, 15, 0, false},
    {"2k", -15, 15, 0, false},
    {"2k5", -15, 15, 0, false},
    {"3k15", -15, 15, 0, false},
    {"4k", -15, 15, 0, false},
    {"5k", -15, 15, 0, false},
    {"6k3", -15, 15, 0, false},
    {"8k", -15, 15, 0, false},
    {"10k", -15, 15, 0, false},
    {"12k5", -15, 15, 0, false},
    {"16k", -15, 15, 0, false},
    {"20k", -15, 15, 0, false},
    {"Master", -15, 15, 0, false}
};
const Parameters p_des2 = {
    {"Lo band", 0, 50, 22, false},
    {"Hi band", 0, 50, 22, false},
    {"Lo band", 0, 50, 22, false},
    {"Hi band", 0, 50, 22, false},
    {"Voice", 0, 1, 0, false, "FEM MALE"},
    {"Voice", 0, 1, 0, false, "FEM MALE"}
};
const Parameters p_des = {
    {"Lo band", 0, 50, 22, false},
    {"Hi band", 0, 50, 22, false},
    {"Lo band", 0, 50, 22, false},
    {"Hi band", 0, 50, 22, false},
    {"Voice", 0, 1, 0, false, "FEM MALE"},
    {"Voice", 0, 1, 0, false, "ST M/S"}
};
const Parameters p_p1a = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Gain", -12, 12, 0, false},
    {"Lo boost", 0, 10, 3, false},
    {"Lo freq", 0, 3, 1, false, "0 30 60 100"},
    {"Lo attenuation", 0, 10, 1, false},
    {"Hi width", 0, 10, 5, false},
    {"Hi boost", 0, 10, 3, false},
    {"Boost freq", 0, 6, 3, false, "3K 4K 5K 8K 10K 12K 16K"},
    {"Hi attenuation", 0, 10, 1, false},
    {"Atten freq", 0, 2, 1, false, "5K 10K 20K"},
    {"Transformer", 0, 1, 1, false, "OFF ON"}
};
const Parameters p_pq5 = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Gain", -12, 12, 0, false},
    {"Lo freq", 0, 4, 2, false, "200 300 500 700 1000"},
    {"Lo boost", 0, 10, 3, false},
    {"Mid freq", 0, 10, 6, false, "200 300 500 700 1k 1k5 2k 3k 4k 5k 7k"},
    {"Mid cut", 0, 10, 2, false},
    {"Hi freq", 0, 4, 2, false, "1k5 2k 3k 4k 5k"},
    {"Hi boost", 0, 10, 2, false},
    {"Transformer", 0, 1, 1, false, "OFF ON"}
};
const Parameters p_wavd = {
    {"Attack a", -100, 100, 20, false},
    {"Sustain a", -100, 100, 10, false},
    {"Gain a", -24, 24, 0, false},
    {"Attack b", -100, 100, 20, false},
    {"Sustain b", -100, 100, 10, false},
    {"Gain b", -24, 24, 0, false}
};
const Parameters p_lim = {
    {"Input gain", 0, 18, 3, false},
    {"Out gain", -18, 0, -1, false},
    {"Squeeze", 0, 100, 5, false},
    {"Knee", 0, 10, 3, false},
    {"Attack", 0.05, 1, .3, true},
    {"Release", 20, 2000, 160, true},
    {"Stereo link", 0, 1, 1, false, "OFF ON"},
    {"Auto gain", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_cmb = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Band solo", 0, 5, 0, false, "OFF Bd1 Bd2 Bd3 Bd4 Bd5"},
    {"Mix", 0, 100, 100, false},
    {"Attack", 0, 19, 8, false},
    {"Release", 20, 3000, 180, true},
    {"Autorelease", 0, 1, 0, false, "OFF ON"},
    {"Sbc speed", 0, 10, 5, false},
    {"Sbc on", 0, 1, 0, false, "OFF ON"},
    {"Xover", -50, 50, 0, false},
    {"Xover slope", 0, 1, 0, false, "12 48"},
    {"Ratio", 0, 13, 5, false, "1.1 1.2 1.3 1.5 1.7 2 2.5 3 3.5 4 5 7 10 LIM"},
    {"Threshold", -40, 0, -18, false},
    {"Gain", -10, 10, 0, false},
    {"Band threshold", -10, 10, 0, false},
    {"Band gain", -10, 10, 0, false},
    {"Band lock", 0, 1, 0, false, "0 1"},
    {"Band threshold", -10, 10, 0, false},
    {"Band gain", -10, 10, 0, false},
    {"Band lock", 0, 1, 0, false, "0 1"},
    {"Band threshold", -10, 10, 0, false},
    {"Band gain", -10, 10, 0, false},
    {"Band lock", 0, 1, 0, false, "0 1"},
    {"Band threshold", -10, 10, 0, false},
    {"Band gain", -10, 10, 0, false},
    {"Band lock", 0, 1, 0, false, "0 1"},
    {"Band threshold", -10, 10, 0, false},
    {"Band gain", -10, 10, 0, false},
    {"Band lock", 0, 1, 0, false, "0 1"},
    {"Meter mode", 0, 2, 0, false, "GR SBC PEAK"}
};
const Parameters p_fac = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Input gain", -20, 0, -3, false},
    {"Threshold", 0, 10, 4, false},
    {"Time", 0, 6, 2, false, "", true},
    {"Bias", 0, 100, 50, false},
    {"Gain", -18, 6, 0, false},
    {"Balance", -100, 100, 0, false}
};
const Parameters p_lec = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Gain", 0, 100, 45, false},
    {"Peak", 0, 100, 40, false},
    {"Mode", 0, 1, 0, false, "COMP LIM"},
    {"Gain", -18, 6, 0, false}
};
const Parameters p_ulc = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Input gain", -48, 0, -18, false},
    {"Out gain", -48, 0, -24, false},
    {"Attack", 1, 7, 4, false},
    {"Release", 1, 7, 4, false},
    {"Ratio", 0, 4, 0, false, "4 8 12 20 ALL"}
};
const Parameters p_enh2 = {
    {"Out gain", -12, 12, 0, false},
    {"Bass gain", 0, 100, 20, false},
    {"Bass freq", 1, 50, 20, false},
    {"Mid gain", 0, 100, 15, false},
    {"Mid q", 1, 50, 20, false},
    {"Hi gain", 0, 100, 20, false},
    {"Hi freq", 1, 50, 25, false},
    {"Solo", 0, 1, 0, false, "OFF ON"},
    {"Out gain", -12, 12, 0, false},
    {"Bass gain", 0, 100, 20, false},
    {"Bass freq", 1, 50, 20, false},
    {"Mid gain", 0, 100, 15, false},
    {"Mid q", 1, 50, 20, false},
    {"Hi gain", 0, 100, 20, false},
    {"Hi freq", 1, 50, 25, false},
    {"Solo", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_enh = {
    {"Out gain", -12, 12, 0, false},
    {"Spread", 0, 100, 25, false},
    {"Bass gain", 0, 100, 20, false},
    {"Bass freq", 1, 50, 20, false},
    {"Mid gain", 0, 100, 15, false},
    {"Mid q", 1, 50, 20, false},
    {"Hi gain", 0, 100, 20, false},
    {"Hi freq", 1, 50, 25, false},
    {"Solo", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_exc = {
    {"Tune", 1000, 10000, 4000, true},
    {"Peak", 0, 100, 40, false},
    {"Zero fill", 0, 100, 12, false},
    {"Timbre", -50, 50, 0, false},
    {"Harmonics", 0, 100, 30, false},
    {"Mix", 0, 100, 30, false},
    {"Solo", 0, 1, 0, false, "OFF ON"}
};
const Parameters p_img = {
    {"Balance", -100, 100, 20, false},
    {"Mono pan", -100, 100, 0, false},
    {"Stereo pan", -100, 100, 0, false},
    {"Shv gain", 0, 12, 3, false},
    {"Shv freq", 100, 1000, 300, true},
    {"Shv q", 1, 10, 2, true},
    {"Out gain", -12, 12, 0, false}
};
const Parameters p_edi = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Stereo input", 0, 1, 0, false, "ST M/S"},
    {"Stereo output", 0, 1, 0, false, "ST M/S"},
    {"St spread", -50, 50, 15, false},
    {"Lmf spread", -50, 50, 0, false},
    {"Balance", -50, 50, 0, false},
    {"Center distance", -50, 50, 0, false},
    {"Out gain", -12, 12, 0, false}
};
const Parameters p_son = {
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Lo contour", 0, 10, 3, false},
    {"Process", 0, 10, 4, false},
    {"Out gain", -12, 12, 0, false},
    {"Active", 0, 1, 1, false, "OFF ON"},
    {"Lo contour", 0, 10, 3, false},
    {"Process", 0, 10, 4, false},
    {"Out gain", -12, 12, 0, false}
};
const Parameters p_amp = {
    {"Preamp", 0, 10, 5, false},
    {"Buzz", 0, 10, 3, false},
    {"Punch", 0, 10, 5, false},
    {"Crunch", 0, 10, 4, false},
    {"Drive", 0, 10, 5, false},
    {"Low", 0, 10, 5, false},
    {"High", 0, 10, 5, false},
    {"Level", 0, 10, 5, false},
    {"Cabinet", 0, 1, 1, false, "OFF ON"}
};
const Parameters p_drv = {
    {"Drive", 0, 100, 45, false},
    {"Even ear", 0, 50, 20, false},
    {"Odd ear", 0, 50, 25, false},
    {"Gain", -12, 12, -3, false},
    {"Lo cut", 20, 200, 60, true},
    {"Hi cut", 4000, 20000, 15000, true},
    {"Lo gain", -12, 12, 0, false},
    {"Lo freq", 50, 400, 140, true},
    {"Hi gain", -12, 12, 0, false},
    {"Hi freq", 1000, 10000, 4000, true}
};
const Parameters p_pit = {
    {"Semitone", -12, 12, 0, false, "", true}, {"Cent", -50, 50, 6, false, "", true},
    {"Delay", 1, 500, 6, true}, {"Gain", 0, 100, 100, false},
    {"Pan", -100, 100, 0, false}, {"Mix", 0, 100, 100, false}
};
const Parameters p_pit2 = [] {
    auto p=dual(p_pit);
    p.push_back({"Hi Cut",2000,20000,14000,true});
    return p;
}();
const std::array<Parameters,61> catalog = {{
    p_hall, // HALL
    p_ambi, // AMBI
    p_rplt, // RPLT
    p_room, // ROOM
    p_cham, // CHAM
    p_plat, // PLAT
    p_vrev, // VREV
    p_vrm, // VRM
    p_gate, // GATE
    p_rvrs, // RVRS
    p_dly, // DLY
    p_3tap, // 3TAP
    p_4tap, // 4TAP
    p_crs, // CRS
    p_flng, // FLNG
    p_phas, // PHAS
    p_dimc, // DIMC
    p_filt, // FILT
    p_rota, // ROTA
    p_pan, // PAN
    p_sub, // SUB
    p_d_rv, // D/RV
    p_cr_r, // CR/R
    p_fl_r, // FL/R
    p_d_cr, // D/CR
    p_d_fl, // D/FL
    p_modd, // MODD
    dual(p_geq), // GEQ2
    p_geq, // GEQ
    dual(p_geq), // TEQ2
    p_geq, // TEQ
    p_des2, // DES2
    p_des, // DES
    p_p1a, // P1A
    dual(p_p1a), // P1A2
    p_pq5, // PQ5
    dual(p_pq5), // PQ5S
    p_wavd, // WAVD
    p_lim, // LIM
    p_cmb, // CMB
    dual(p_cmb), // CMB2
    p_fac, // FAC
    dual(p_fac), // FAC1M
    dual(p_fac), // FAC2
    p_lec, // LEC
    dual(p_lec), // LEC2
    p_ulc, // ULC
    dual(p_ulc), // ULC2
    p_enh2, // ENH2
    p_enh, // ENH
    dual(p_exc), // EXC2
    p_exc, // EXC
    p_img, // IMG
    p_edi, // EDI
    p_son, // SON
    dual(p_amp), // AMP2
    p_amp, // AMP
    dual(p_drv), // DRV2
    p_drv, // DRV
    p_pit2, // PIT2
    p_pit, // PIT
}};
