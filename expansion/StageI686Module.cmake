# Stage the exact module produced by the nested GNU i386 build.
file(READ "${module_path}" module)
if(IS_SYMLINK "${destination}")
  # Upgrade bundles produced by the older single-module build rule.
  file(REMOVE "${destination}")
endif()
file(MAKE_DIRECTORY "${destination}")
get_filename_component(filename "${module}" NAME)
file(COPY_FILE "${module}" "${destination}/${filename}" ONLY_IF_DIFFERENT)
