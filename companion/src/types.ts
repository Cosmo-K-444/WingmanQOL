export interface Track { id: number; name: string; volume: number; pan: number; mute: boolean; solo: boolean; }
export interface Pad { id: number; name: string; volume: number; }
export interface Job { id: string; type: string; status: string; progress: number; }
export interface UnitState {
  unit: { firmware: string; modVersion: string; connected: boolean };
  transport: { playing: boolean; bpm: number; sequence: number };
  tracks: Track[]; pads: Pad[];
  metronome: { on: boolean; volume: number; countInBars: number };
  routing: { direction: string; buffer: number; preset: string; helperPresent: boolean };
  jobs: Job[];
}
export interface FileNode { name: string; path: string; kind: 'folder' | 'file'; children?: FileNode[]; size?: number; }
export const MCP_TOOLS = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job'] as const;
