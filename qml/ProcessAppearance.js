.pragma library

const palette={"desktopcomputer":"#526683","globe":"#e27132","hammer":"#538dba",
                         "music_note":"#ec4564","waveform":"#1a3741","photo":"#37a579",
                         "envelope":"#168af7","folder":"#57adf1","paperplane":"#32a9ee",
                         "doc_text":"#e5a539","book":"#e5604e","wifi":"#437ee2","chart_bar":"#299063",
                         "arrow_2_circlepath":"#7a8091","link":"#729264","arrow_right_arrow_left":"#517cb2",
                         "calendar":"#db5260","gear":"#8f98a5"}
function colorFor(glyph) {return palette[glyph] || "#363d4a"}
