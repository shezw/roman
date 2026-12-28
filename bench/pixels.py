"""Pixel acceptance limits shared by host and board runs."""

# Associated channel error in bytes. Antialiased corners can diverge locally.
# Also bound the mean so a systematic one-level shift is caught in vector cases.
def tolerance(name):
    if name=='clip_in':return 8,0.1
    if name.startswith(('round','shadow_card','shadow_photo')):return 24,0.25
    if name in ('perspective','backdrop','gradient','group'):return 16,0.25
    return 1,0.5
