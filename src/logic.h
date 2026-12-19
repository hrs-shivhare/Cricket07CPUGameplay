#ifndef CRICKET07_CPU_GAMEPLAY_LOGIC_H
#define CRICKET07_CPU_GAMEPLAY_LOGIC_H
typedef struct CPU_Format {
    double percent[4], run_rate[4];
    int chase_threshold, opportunity_percent, c;
    double boundary_percent[3];
    int cutoff[3], six_percent[3], acceleration_percent;
} CPU_Format;
typedef struct CPU_Config {
    int remove_halfway_gate, scoring_opportunity_acceleration_divisor;
    int fix_live_chase_run_rate;
    CPU_Format twenty, fifty;
} CPU_Config;
void CPU_DefaultConfig(CPU_Config *config);
int CPU_ShouldAccelerateFirst(const CPU_Config *config, int allotted_overs, int completed_overs, int legal_balls_this_over, int batting_team_runs);
int CPU_PassesScoringCutoff(const CPU_Config *config, int allotted_overs, int batting_type, int random_value);
int CPU_BoundaryRuns(const CPU_Config *config, int allotted_overs, int batting_type, int random_percent);
int CPU_AcceleratedT(const CPU_Config *config, int allotted_overs, int t);
int CPU_OpportunityC(int numerator, int percent);
#endif
