if [ ! -d "env" ]; then
	case "$OSTYPE" in
		darwin*)
			# The engine's Python at the version PythonVersions.txt selects (python_versions.sh needs bash)
			"$(bash -c '. ../../ThirdParty/Python3/python_versions.sh && python_versions Mac >/dev/null && printf "%s" "$PYTHON_EXE"')" -m venv env
			;;
		*)
			# For daphne4.0.0 -> ImportError: libffi.so.6: cannot open shared object file: No such file or directory
			curl -LO http://archive.ubuntu.com/ubuntu/pool/main/libf/libffi/libffi6_3.2.1-8_amd64.deb
			sudo dpkg -i libffi6_3.2.1-8_amd64.deb
			"$(bash -c '. ../../ThirdParty/Python3/python_versions.sh && python_versions Linux >/dev/null && printf "%s" "$PYTHON_EXE"')" -m venv env
			;;
	esac
fi

. ./env/bin/activate
python -m pip install --upgrade pip
pip install -r requirements.txt
local install_exit_code = $?
if [ $install_exit_code -ne 0 ]; then
	rm -rf env
	exit $install_exit_code
fi
