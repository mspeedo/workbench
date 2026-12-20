void prepareColor(const cp_cal::Optic& optic,float* gains){
    auto& match=cp_cal::matches[optic];
    for(unsigned i=0;i<2;++i)for(unsigned j=0;j<3;++j){
        if(!match.valid){
            gains[4*i+j]=cp_fit::baseline[i][j];
            continue;
        }
        auto& current=match.current[i][j];
        current+=(match.gains[i][j]-current)*.15f;
        gains[4*i+j]=current;
    }
}
