/* agent_ref.h -- renderer side of the agent debug commands (not id code) */
#ifndef AGENT_REF_H
#define AGENT_REF_H

void		AgentRef_Init (void);
qboolean	AgentRef_CaptureWanted (void);
qboolean	AgentRef_StatsWanted (void);
void		AgentRef_PublishStats (const char *stats);
void		AgentRef_WriteCapture (const byte *rgb, int w, int h);	// top-down RGB

#endif
