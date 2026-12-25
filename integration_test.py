"""Offline integration test: mock only the SSH transport, use the OS SFTP server."""
import re, os, pathlib, pty, select, signal, tempfile, time, shutil
Path = pathlib.Path
exe = Path(__file__).resolve().parent / 'build' / 'orbit-test'
server = next(Path(p) for p in ['/usr/libexec/sftp-server','/usr/lib/openssh/sftp-server','/usr/libexec/openssh/sftp-server'] if Path(p).exists())
with tempfile.TemporaryDirectory() as tmp:
    base = Path(tmp)
    left, right = base/'left', base/'right'
    left.mkdir(); right.mkdir(); (base/'.orbitssh').mkdir()
    (base/'.ssh').mkdir()
    config=base/'.ssh/config'
    config.write_text('Host stage\n HostName node.invalid\n User ops\n Port 2244\n ServerAliveInterval 35\n')
    other=base/'other';other.mkdir()
    editor=base/'edit';editor.write_text('#!/bin/sh\nprintf edited >> "$1"\n');editor.chmod(0o700)
    viewer=base/'open';viewer.write_text('#!/bin/sh\ncp "$1" "$HOME/viewed"\n');viewer.chmod(0o700)
    (base/'xdg-open').symlink_to(viewer)
    (base/'.orbitssh/hosts').write_text('"Test" "test" "" "" 0 0 "" "" ""\n"Second" "other" "" "" 0 0\n')
    with (base/'.orbitssh/hosts').open('a') as f: f.write('"192.0.2.13" "192.0.2.13" "" "" 0 0\n')
    name = '测试 data.bin'
    content = os.urandom(210000)
    (left/name).write_bytes(content)
    mock = base/'ssh'
    mock.write_text('''#!/bin/sh
case " $* " in *' other '*) REMOTE="$HOME/other";; esac
case " $* " in
 *' -N '*)
   if test -f "$HOME/auth-test"; then
     "$SSH_ASKPASS" "demo@test's password: " | grep -qx 'example-test-only' || exit 1
   fi
   touch "$2"; exec sleep 45;;
 *' -tt '*) echo SHELL_READY; exec /bin/sh -i;;
 *' -s '*' sftp ') exec "$SFTP_SERVER" -d "$REMOTE";;
 *) cat >/dev/null; echo 'ORBIT Linux 21 12 100 20 400 5 0.4'; exec sleep 45;;
esac
''')
    mock.chmod(0o700)
    pid,fd = pty.fork()
    if not pid:
        os.chdir(left)
        os.environ.update(HOME=tmp,PATH=tmp+':/usr/bin:/bin',REMOTE=str(right),SFTP_SERVER=str(server))
        os.environ.update(SHELL='/bin/sh',VISUAL=str(editor))
        os.execv(exe,['orbit'])
    def step(keys, expected='', delay=.35):
        print(expected,flush=True)
        if keys: os.write(fd,keys.encode())
        end=time.monotonic()+delay; buf=b''
        while time.monotonic()<end and select.select([fd],[],[],max(0,end-time.monotonic()))[0]:
            try: b=os.read(fd,65536)
            except OSError: break
            if not b: break
            buf+=b
        assert expected.encode() in buf, (expected,buf[-250:])
        return buf
    def click(x,y):
        return f'\x1b[<0;{x};{y}M\x1b[<0;{x};{y}m'
    def wheel(up):
        return f'\x1b[<{64 if up else 65};5;5M'
    try:
        first=step('', '192.***.***.13',.7);assert b'192.0.2.13' not in first and b'v0.4.1' in first
        step('\x0e','本地 LOCAL');step('echo LOCAL_OK\r','LOCAL_OK');step('exit\r','ORBIT',.8)
        step(click(4,24),'操作帮助');step(click(20,23),'ORBIT')
        step(click(14,24),'192.0.2.13');step('m','192.***.***.13')
        step('G','3/3');step('\x1b[5~','1/3');step('\x1b[6~','3/3');step('g','1/3')
        step('/sec oth','1/3');step('zzz','无匹配');step('\x1b','1/3')
        step('js','已收藏');step('v','Second');step('q');step('s','已取消收藏');step('v','Second');step('q')
        db=base/'.orbitssh/hosts'; saved=db.read_bytes()
        step('dyes\r','u 撤销');assert b'Second' not in db.read_bytes()
        step('u','已恢复主机记录');assert saved==db.read_bytes()
        step('v','Second');step('q');print('PASS live search, navigation, stable selection, undo')
        step(click(9,5),'用户名：');step(click(25,20),'主机配置')
        step(click(9,3)*2,'显示名称 ›');step('\x1b');step('q','ORBIT')
        frame=step(click(9,4)*2,'SHELL_READY',.8)
        clock=rb'(?:\x1b\[[0-9;]*m)*\d\d:\d\d:\d\d'
        assert re.search(rb'\x1b\[19;73H'+clock,frame) and '┄'.encode() in frame
        assert all(label in frame for label in (b'CPU ',b'RAM ',b'ROOT ',b'LOAD '))
        compact=step('\x10','CPU ')
        assert re.search(rb'\x1b\[23;73H'+clock,compact) and '┄'.encode() not in compact
        step('\x1d');assert re.search(rb'\x1b\[23;73H'+clock,step('\x1d','CPU '))
        step('\x10','┄')
        step('\x07','高亮关');step('\x07','高亮开')
        out=step('echo redraw_check\r','redraw_check');assert '新建'.encode() not in out
        step('i=0; while [ $i -lt 90 ]; do echo ROW$i; i=$((i+1)); done\r','ROW89',.8)
        step(wheel(True),'回看');step(wheel(False),'ROW89')
        step('\x0b','回看');step('\x0a','ROW89');step('\x0b','回看');step('\x1b','ROW89')
        step('\x18','ORBIT',1);step('\r','SHELL_READY',.8);step(click(30,24),'LOCAL',.6)
        step(click(48,1),'选择主机');step('\x1b','LOCAL')
        step(click(6,4),'LOCAL');step(click(1,4),'标记 1');step(click(1,4),'标记 0')
        step('t','完成',.8);assert (right/name).read_bytes()==content
        (left/name).write_bytes(b'no overwrite');step('t','!');assert (right/name).read_bytes()==content
        (left/name).unlink();step('R\ty');step('\tp','完成',.8);assert (left/name).read_bytes()==content
        step('\tafoo\r','foo');assert (right/'foo').is_dir()
        step('r\x15bar\r','bar');assert (right/'bar').is_dir()
        step('dyes\r');assert not (right/'bar').exists()
        (left/'folder').mkdir();(left/'folder'/name).write_bytes(content)
        step('R\tg');step('t','完成',.8);assert (right/'folder'/name).read_bytes()==content
        step('\x0cG');step('o','输入 yes');step('yes\r','清理副本',.7);assert (base/'viewed').read_bytes()==content
        step('q');step('e','确认写回',.8);step('yes\r','已写回',.8);assert (right/name).read_bytes()==content+b'edited'
        step('\x08s','大小');step('s','时间');step('s','类型');step('s','名称');step('q','SHELL_READY')
        step('\x14','新建标签');step('j\r','SHELL_READY',.8);step(click(5,24),'SHELL_READY');step(click(20,24),'SHELL_READY')
        step('\x08','SHELL_READY');step('\x0c','SHELL_READY')
        step('marker=remote\r');step('\x0e','本地 LOCAL');step('marker=local\r')
        frame=step('\x02','左右');assert b'SHELL_READY' in frame and b'LOCAL' in frame and '│'.encode() in frame
        step(click(33,4),'> 2 左右');step('echo $marker\r','remote')
        step('\x0c','> 3 左右');step('echo $marker\r','local')
        assert '────'.encode() in step('\x0f','上下')
        assert '┴'.encode() in step('\x0f','网格')
        import termios
        termios.tcsetwinsize(fd,(30,100));step('','网格');step('stty size\r','13 100')
        termios.tcsetwinsize(fd,(24,80));step('','网格');step('\x02','本地 LOCAL')
        step('\x08','SHELL_READY');step('\x06','Second')
        frame=step('V','全部主机');assert b'Test' in frame and b'Second' in frame and b'LOCAL' not in frame
        step(' ','已选 1');frame=step('v','仅选中  1/1');assert b'Second' not in frame
        step('h','Test');step('V','仅选中  1/1');step('v','全部主机');step('jl','Second')
        step('\x08b0\r','LOCAL');step('q','SHELL_READY');step('\x0c','本地 LOCAL');step('\x18','SHELL_READY',.8)
        print('PASS local shell, split layouts, mouse focus, resize, overview filter and binding')
        step('\x06','Second');step('\x0b','Test');step('\x0a','Second')
        (left/'deploy.txt').write_text('both');step('R/deploy\r');step('M','分发');step(' j \r','输入 yes');step('yes\r','完成 2 / 2',.9)
        assert (right/'deploy.txt').read_text()==(other/'deploy.txt').read_text()=='both'
        step('q');step('\x0b','Test');step('\x0c/data\r');step('M','分发');step('j \ryes\r','完成 1 / 1',.9)
        assert (other/name).read_bytes()==content+b'edited'
        step('q');step('\x08b','选择主机');step('2\r','Second')
        (other/'left.bin').write_bytes(content);(right/'right.bin').write_bytes(content[::-1])
        step('R/left.bin\r');step('t','完成',.8);assert (right/'left.bin').read_bytes()==content
        (other/'left.bin').write_bytes(b'changed');step('t','!');assert (right/'left.bin').read_bytes()==content
        step('\x0c/right.bin\r');step('y\x08p','完成',.8);assert (other/'right.bin').read_bytes()==content[::-1]
        step('\x0c/folder\r');step('t','完成',.8);assert (other/'folder'/name).read_bytes()==content
        step('\x08b0\r','LOCAL');step('\x0cb2\r','Second');step('b1\r','Test')
        print('PASS remote panes: stream both directions, recursive copy, no overwrite, switch both endpoints')
        step('q','SHELL_READY');step('\x18','Second',1);step('q','SHELL_READY');step('exit\r','ORBIT',1)
        print('PASS multi-tab switching, local viewer, edit/writeback, sort controls, fan-out, remote relay')
        step('\r','SHELL_READY',.8);step('\x18','ORBIT',1)
        step('\r','SHELL_READY',.8);step('\x04','ORBIT',1)
        hidden=step('i','ops')
        assert b'node.invalid' not in hidden and b'2244' not in hidden and b'ops@' not in hidden
        step('m','ops@node.invalid:2244');step('\r','已导入 1')
        hidden=step('m','ops');assert b'node.invalid' not in hidden and b'2244' not in hidden
        step('m','ops@node.invalid:2244')
        step('/stage\r');step('r\x15Staging\r','Staging')
        db=base/'.orbitssh/hosts'; before=db.read_text()
        assert '"Staging" "stage" "" "Config"' in before and '2244' not in before
        config.write_text(config.read_text().replace('2244','2299'))
        step('R','ops@node.invalid:2299');step('e','继承');step('jj\ralt.invalid\r','ops@alt.invalid:2299')
        step('\x1b','ORBIT');assert db.read_text()==before
        step('ejj\ralt.invalid\rj\rdev\rj\r2201\rs','dev@alt.invalid:2201')
        assert '"dev@stage" "2201"' in db.read_text() and '"alt.invalid"' in db.read_text()
        step('e','手动');step('jjxjxjxs','ops@node.invalid:2299');assert db.read_text()==before
        print('PASS alias import, rename, refresh, cancel, overrides, restore, legacy records')
        step('a','主机配置');step('\rdemo@test\rk\rAccount\rjjjj\r2222\rj\rQA\rjjj\r45\rs','Account');step('/\x15Account\r');step('v','demo@test:2222');step('q')
        (base/'auth-test').touch()
        step('\r','登录密码',.8);step('example-test-only\r','记住密码',.8);step('y','SHELL_READY',.8);step('\x18','ORBIT',1)
        step('p','已保存');step('q');step('\r','SHELL_READY',.9);step('\x18','ORBIT',1)
        step('p','已保存');step('dyes\r','已忘记');step('\r','登录密码',.8);step('example-test-only\r','记住密码',.8);step('n','SHELL_READY',.8);step('\x18','ORBIT',1)
        step('p','未保存');step('q');step('q')
        records=(base/'.orbitssh/hosts').read_text();assert 'example-test-only' not in records and '"45"' in records
        print('PASS config, askpass, opt-in, reuse, forget, decline, no secret in host records')
        print('PASS SFTP upload/download, no overwrite, mkdir/rename/delete, directory copy, exit, Ctrl-X, Ctrl-D')
    finally:
        if not os.waitpid(pid,os.WNOHANG)[0]:
            os.kill(pid,signal.SIGTERM)
            for _ in range(20):
                if os.waitpid(pid,os.WNOHANG)[0]:break
                time.sleep(.05)
            else:
                os.kill(pid,signal.SIGKILL);os.close(fd)
