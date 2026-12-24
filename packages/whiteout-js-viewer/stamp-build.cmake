# Writes DIR/wf-build.js, exporting BUILD: a hash of the runtime and shaders.
file(GLOB_RECURSE _files "${DIR}/shaders/*.bls") # sorted, so the hash is stable
set(_all "")
foreach(_f "${DIR}/wf-core.wasm" "${DIR}/wf-core.js" ${_files})
    file(SHA256 "${_f}" _hash)
    string(APPEND _all "${_hash}")
endforeach()
string(SHA256 _build "${_all}")
string(SUBSTRING "${_build}" 0 16 _build)
file(WRITE "${DIR}/wf-build.js" "export const BUILD = '${_build}';\n")
