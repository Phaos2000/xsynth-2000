-- GPL-2.0-or-later. Invoked twice by run_native_reaper.py on a disposable runner.
local r = reaper
local root = assert(os.getenv("XS_REAPER_ROOT"))
local phase = assert(os.getenv("XS_REAPER_PHASE"))
local target = root .. "/xsynth-native.rpp"

local function log(s)
  local f = assert(io.open(root .. "/session.log", "a"))
  f:write(phase, " ", s, "\n")
  f:close()
end

local function protected(fn)
  return function()
    local ok, err = xpcall(fn, debug.traceback)
    if not ok then log("FAIL " .. tostring(err)) end
  end
end

local function findCutoff(t)
  for p = 0, r.TrackFX_GetNumParams(t, 0) - 1 do
    local ok, name = r.TrackFX_GetParamName(t, 0, p, "")
    if ok and name == "VCF cutoff" then return p end
  end
  error("Missing VCF cutoff")
end

local function run()
  assert(phase == "create" or phase == "reopen")
  assert(r.CountTracks(0) == 1, "track count")
  local t = assert(r.GetTrack(0, 0))
  if phase == "create" then
    local preset = assert(os.getenv("XS_REAPER_PRESET"))
    local expectedCutoff = assert(tonumber(os.getenv("XS_REAPER_PRESET_CUTOFF")))
    local p = findCutoff(t)
    local sentinel = expectedCutoff < .5 and .875 or .125
    assert(r.TrackFX_SetParamNormalized(t, 0, p, sentinel), "set pre-load sentinel")
    local function snapshot(label)
      local supported, chunk = r.TrackFX_GetNamedConfigParm(t, 0, "vst_chunk")
      if supported then
        local f = assert(io.open(root .. "/vststate-" .. label .. ".txt", "w"))
        f:write(chunk); f:close()
      end
      log(string.format("state=%s chunk_chars=%d cutoff=%.17g expected=%.17g", label,
                        supported and #chunk or 0, r.TrackFX_GetParamNormalized(t, 0, p), expectedCutoff))
    end
    snapshot("before")
    local function activate(query)
      local returned = r.TrackFX_SetPreset(t, 0, query)
      local current, label = r.TrackFX_GetPreset(t, 0, "")
      local value = r.TrackFX_GetParamNormalized(t, 0, p)
      log(string.format("preset query=%s returned=%s current=%s label=%s cutoff=%.17g",
                        query, tostring(returned), tostring(current), tostring(label), value))
      return math.abs(value - expectedCutoff) < .00001
    end
    local loaded = activate(preset)
    if not loaded then
      local basename = preset:match("([^/]+)%.vstpreset$")
      loaded = activate(basename) or activate(basename .. ".vstpreset")
      if not loaded then
        local _, total = r.TrackFX_GetPresetIndex(t, 0)
        log("available preset count=" .. tostring(total))
        for index = 0, total - 1 do
          if r.TrackFX_SetPresetByIndex(t, 0, index) then
            local _, selected = r.TrackFX_GetPreset(t, 0, "")
            if selected:find(basename, 1, true)
                and math.abs(r.TrackFX_GetParamNormalized(t, 0, p) - expectedCutoff) < .00001 then
              loaded = true
              log("loaded factory entry by host preset index=" .. tostring(index))
              break
            end
          end
        end
      end
    end
    snapshot("after")
    log("FACTORY-PRESET loaded=" .. tostring(loaded) .. " expected=" .. tostring(expectedCutoff))
    local previous = r.TrackFX_GetParamNormalized(t, 0, p)
    local targetValue = previous > .5 and .34375 or .71875
    assert(r.TrackFX_SetParamNormalized(t, 0, p, targetValue), "change cutoff")
    local f = assert(io.open(root .. "/expected-cutoff.txt", "w"))
    f:write(string.format("%.17g", targetValue))
    f:close()
    local take = assert(r.GetActiveTake(assert(r.CreateNewMIDIItemInProj(t, 0, 8, false))))
    for k = 0, 7 do
      local start = r.MIDI_GetPPQPosFromProjTime(take, k)
      local finish = r.MIDI_GetPPQPosFromProjTime(take, k + .85)
      assert(r.MIDI_InsertNote(take, false, false, start, finish, 0, 48 + k, 104, false))
    end
    r.MIDI_Sort(take)
  end
  local ok, name = r.TrackFX_GetFXName(t, 0, "")
  assert(ok and name:match("^VST3i: Xsynth 2000") and r.TrackFX_GetCount(t) == 1, "wrong instrument")
  assert(not r.TrackFX_GetOffline(t, 0) and r.TrackFX_GetEnabled(t, 0), "offline or bypassed")
  local f = assert(io.open(root .. "/expected-cutoff.txt", "r"))
  local expected = assert(tonumber(f:read("*a")))
  f:close()
  assert(math.abs(r.TrackFX_GetParamNormalized(t, 0, findCutoff(t)) - expected) < .00001, "cutoff mismatch")
  local take = assert(r.GetActiveTake(assert(r.GetTrackMediaItem(t, 0))))
  local _, notes = r.MIDI_CountEvts(take)
  assert(notes == 8, "MIDI recall mismatch")
  -- Bounce from the unplayed instrument in each process before realtime playback.
  r.GetSetProjectInfo_String(0, "RENDER_FILE", root, true)
  r.GetSetProjectInfo_String(0, "RENDER_PATTERN", phase, true)
  r.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true)
  for key, value in pairs({RENDER_SETTINGS=0, RENDER_SRATE=48000, RENDER_CHANNELS=2,
      RENDER_BOUNDSFLAG=0, RENDER_STARTPOS=0, RENDER_ENDPOS=2, RENDER_TAILFLAG=0,
      RENDER_DITHER=0, RENDER_NORMALIZE=0, PROJECT_SRATE=48000, PROJECT_SRATE_USE=1}) do
    r.GetSetProjectInfo(0, key, value, true)
  end
  r.Main_OnCommand(42230, 0) -- Render using project settings, auto-close dialog.
  local rendered = assert(io.open(root .. "/" .. phase .. ".wav", "rb"), "offline render missing")
  assert(rendered:seek("end") > 44, "empty offline render")
  rendered:close()
  r.TrackFX_Show(t, 0, 3)
  r.SetEditCurPos(0, false, false)
  local realtime = os.getenv("XS_REAPER_OFFLINE_ONLY") ~= "1"
  if realtime then r.OnPlayButton() end
  local start = r.time_precise()
  local peak, duration, window = 0, 0, false
  local function poll()
    if r.TrackFX_GetFloatingWindow(t, 0) then window = true end
    duration = math.max(duration, r.GetPlayPosition())
    for c = 0, 1 do
      local x = r.Track_GetPeakInfo(t, c)
      assert(x == x and x >= 0 and x < 100, "invalid track peak")
      peak = math.max(peak, x)
    end
    if r.time_precise() - start < 2 or r.time_precise() - start < 8 and (not window or (realtime and (duration < 2 or peak < 1e-6))) then
      r.defer(protected(poll))
      return
    end
    assert(window, "REAPER parameter window never opened")
    if realtime then assert(duration >= 2 and peak > 1e-6, "transport stalled or silent") end
    r.OnStopButton()
    r.TrackFX_Show(t, 0, 2)
    if phase == "create" then r.Main_SaveProjectEx(0, target, 8) end
    -- Recall phase only opened and closed the window; guard against a save prompt.
    if phase == "reopen" then r.GetSetProjectInfo(0, "DIRTY", 0, true) end
    log(string.format("PASS cutoff=%.9g realtime=%s peak=%.9g position=%.3f hostWindow=true",
                      expected, tostring(realtime), peak, duration))
    r.defer(function() r.Main_OnCommand(40004, 0) end)
  end
  r.defer(protected(poll))
end

local function start()
  log("version=" .. r.GetAppVersion() .. " OS=" .. r.GetOS())
  if phase == "create" then
    assert(r.CountTracks(0) == 0, "expected an empty project")
    r.InsertTrackAtIndex(0, false)
    assert(r.TrackFX_AddByName(r.GetTrack(0, 0), "VST3i: Xsynth 2000", false, -1) == 0, "insert VST3i")
  end
  local t = assert(r.GetTrack(0, 0))
  local startTime = r.time_precise()
  local function ready()
    -- Wait for deferred FX creation before requesting a host preset.
    if r.time_precise() - startTime < 1 then r.defer(protected(ready)); return end
    for _, key in ipairs({"fx_type", "fx_ident", "fx_name"}) do
      local ok, value = r.TrackFX_GetNamedConfigParm(t, 0, key)
      log(key .. "=" .. tostring(ok) .. " " .. tostring(value))
    end
    log(string.format("parameters=%d offline=%s enabled=%s", r.TrackFX_GetNumParams(t, 0),
                      tostring(r.TrackFX_GetOffline(t, 0)), tostring(r.TrackFX_GetEnabled(t, 0))))
    for index = 0, math.min(3, r.TrackFX_GetNumParams(t, 0) - 1) do
      local _, name = r.TrackFX_GetParamName(t, 0, index, "")
      log("parameter " .. index .. " " .. name)
    end
    run()
  end
  r.defer(protected(ready))
end

r.defer(protected(start))
