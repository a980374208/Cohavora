// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { util } from '@kit.ArkTS';

const PROBE_ULAW_BASE64_CHUNKS: Array<string> = [
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '/////////////////////////////////////////////////////////////////////////v//////',
  '/////////39/f////////3//f3///////////////////3/+/v//f///////////////////////////',
  '/////////////v///v7///7//////////v//////f/////////9/f///////////////////f/9///9/',
  '/35+f////3///39/f////39///9/f/////9/f3////////////9/f///f35+f39/f3////9/////f39/',
  'f39//39///9/f39///////////9/////f3///////////////////////////////////////39/////',
  '//////////////////////9/f3////9/////f3////////////////////////7+/v///v////////9/',
  'f39/f39/f///f3/////////////////+/f39/f39/v7//////39+fn5+fn5+fn5+fn5///////////7/',
  '/vz7+/v7+/v8/f7+/v7/fn5+fn59fX19fX19fX5+fn9////+/v78+ff29vX19fb4+vv7/P3+f35+fXx8',
  'e3t7enp6ent8fHx9fX5+//nz7+3s6uno6ers7e/w9Pj7/n59e3l4d3d2dXV1dXV1dnZ3eHl9+fLu7evq',
  '6enq7O7v8vb6/n58e3l4d3d3d3Z2dnZ3d3h5eXx8fu/m39za2dfX2Nve4+nu+XpwbmxsamlpaWpqampr',
  'bG1ub3F1e3/y3tbPzczKycnKztPZ3uf3bmZgX15cW1lZWlpaWVpbXmNnbXT47t/OyMPAwL++wMTK0trq',
  'fmJZVFNTUlFPUFBTUVNTVVpfZm197+XdzMW/vb28vL2/xs3V4/JqWFNOTk5LS0pLTE5MUU9XXmRy/Ovf',
  '2szDv7y7u7m8vcHK0t38a1dRTk1NTUtKTEpQS1FOV1tkc3Xf5dTUv8O5u7m4uru/xdLYa2xOTkdJSEhI',
  'R0lKTE9OVVRhaXrq49nS0sK/u7i4urS+uMnK3nhcT0hEQ0JDR0JLSU1XTmFXY/1u2vfP3M3Mvb+2ura4',
  't7y9y9PyX09LP0M+QUNCSEhNU1dcXmxr5XzZ59LXzLzEtL2zubS8vMfU21dZRkBAPUA/QUVJTFpUaGN7',
  '7ene3drU1cy+w7a7tri1vbnLy+NgVkdAPz09Qz1JRE9aV/hl4ezZ3dfX2dDNvsS4u7q0vLa9xsR910xb',
  'PUo5RjxAREJPVFf3Z9/f2tjW3NTaycXCu766uLy6vcjF5ONhTkpDQkBBQEdGTVZXeXHn3OLQ5c3vysfH',
  'usK5vbm9vMXK0vp8VUtMP0o+SURLTFFdX+913uXa2drb2cvGwru+u7i/t8S/ztHxfFRQSUVIQEtCUUdf',
  'Tvxf7+Z90f3O7sTMvb27vLe/t8PBy9vgXF9JTUJKQE1BUEdfTe9V5nrt2+vZ3snHv7u7u7W+tsK/zc/8',
  '+E5RRUhCR0JJSEtaS+1N1VTRatbt0cLLt7+2urS8tsPBzN3qWVNISUBJPkxAUElXV15q/f/l5+TUv9Ky',
  'xrK5tbe4vsDN03RoS05CRUFARkNITUlhTnNefPTs68XKvbe6tbG6sL27xczieFJJRz8/QDxIPk9KWF9r',
  '5ezY3dbPu86xv7O2tLm2xMDW5mBJSz1COz89R0JRU1zg/8/ay9/AvcKyvLS0tri7wM/OXlJPPUY8Pj8/',
  'RUtOYWLu2e3I88O5zK29srOzvrXMz85Gaj5CPjw+PkFITVNscuDU3MzWyLPOrbe4rbq7vMpkzD5VQjpE',
  'Oz5GPlBKWWle23HN78u8u7utt7OtyrXK5u5ZP0w+PUI9P0hCUkleWHDn99Heu7fBqbywrM2x0tNoXkVC',
  'Rjs/RTtLQkZQT1ps9OzS0K7Nq6+2rLLGt+J2c0ZDQEA6RTw9STtOSkr+X+PP0KzDrKu0rq7LvctId0Y7',
  'RD06RD0+Rz9NS1ZtX8rvxazCrKq1sq7PzchBVkc/PEg8O0s5RURGS11s/srcta69p627qr/OxnhLT009',
  'Pks1QT43RzxLTlbX8cq4rberqrutus3Z10tGXDxAQz05QTs8RkJWWd/YzbistK2ptrS3yHnlW0BORD4/',
  'PT05PT48TEpz9c/Muau5rqy4ub/GaGRyRUxKQUI9Pjw6Qz5PUHHV28WysbOurri6vtFreFVHS0dDPz8+',
  'Oz4+RExX99zRwLS0s7Czu77F1n5rXU9PSkZCPj49P0BIT17r3tC9uLq4trrAxsva7PxuWlJNSERAQEJE',
  'SlBbbfndw7y9uri7w8fN2uHt+mZaUElGQkFER01SXGpv7cq/wMC9vsfNz9Te5u/8YlZPS0lHSExPU1hf',
  'ZHjOxsjNyMXM1tLP0t7o+mdYT09PTlFSVFVYW2BvzsXKz83O3ejd2N3pdl9YVFVbXGFoZ2BhbP3r18bK',
  '6n7d3f195N30YFtaXGH6de18Y2l0737k4u9hYODb+WVkZXf++/h5Z397YXTm33F3evBvZeDW61xXVu7X',
  '2HhaUmjd5uXv9HR1b3vu6efjXFBf0MrvWE983+Rreu3tW2Hs4eru921l9trmZFto2+J1Wvhw/OHb9l5c',
  'e+vq6vd1YX3m6Xd3/d9iXm/P3VxTX93wfHDk4u1hb+zfZ17x4OhwX/bl319jY+Pc5G5Tbd/c9G3tdVxv',
  '2dTpZlBb8tbt7m9r8XJ7/t/1ZF3v3e9jeP7jcWhq8eDpbGFp8930W17h3elmWmzc2OteXmvfemzw6els',
  'Zfvm9/1hcW/k/nL46mVbb9vNalRO4NbZZllo7O5n7PftbnNl8N/nW1101tr+UV162dffXFRZ0tTYVVRc',
  '5NjWeFJNedDN7VNTYN/T5mVVW9/T1m9TUnPP1nxWVO7R03FaWnrq3+34YnFo7vLja2J24f9fa+fPa1xS',
  '4dXTUU9dz8rXTUJYzcTUUUlb2tF6Zmnvcn7s3vNoT2Llz9tmUl3d6+X59mNoXe3c035eVmLg3OV1cHFi',
  'cOvi5Hz+Y15x19TkYFBX99jd4vdjbl5x6Nn9WlbfzNtTSG7Sy/ZPUPTT129XX+rpfW1w4OBtWGPw1Nx9',
  'WGN53uFzZWfx5/Fke+LaalZP8tPNfE9U6tbbWU5rzc71Tk5+0dl0Y23+dGP82NtsVFrkzt1ZUVzcz9d0',
  'Wl1q4ebe6vdfY3PZ1/FZXe3a4GVWVmLr2tHc/ltceObf5ez+e2n74NfebVdWd9zZ4M/Bvc5KOD3yvLnM',
  'TDw/W87EyeRVSU1s08zUbldUZ/Hk93pv9e/rcmxlcuy/r6u3RiknPLWmq98vKDLvta+7Xzs3RNu+vtJU',
  'SFLm0+FpVmvd0uJhT1Z806+hnrArFhY0nZGZUxkUJrKbn70vKTbkw9FUXdC6wvk2NT/KtbXNRzk8X8rC',
  'yuevn5u4Hw4SQpSLljsQDiGplpq7KiIv27XJXEPdvLbWOi014LOtu040M0fOvL7UUM2kmqEzEQwbpIuK',
  'oBwLDi6ckJnPIx4r1bi86mHRur5dMys3xK6pu0QsLj7BtrXRTECyoJq2Hw4RNJeLkMsTDBfNl5OgOx8f',
  'NcGvuvRUZcPFejcxOsmtqLdMKSgzxa2ouk8vLz26npifQxYOGMqRjJc9FA8cvZmXp0AkJTjPt8PaXNzI',
  'xXo8NTnjuK65+jcvO2i7trz3ST1IXte7pp6ieBwQFkCZjZK9GQ4VQZ6VnMUpHylNurW+4Grc1d1IOjhQ',
  'wrKyyUMzMkbNt7nDV0A/TOrNz9a4qqKsPRwVHseYkptSGhUdfaKbpdAvKS9OzcLL0M7JzmQ/OD39v7S6',
  '2UI5OlDPv8DMZE9LUl7u4NzZ2O7xwq+nrk8jGyJ9oJmf1CYeJ1mxq7XdTElbZFFDR3fAtrrZQDU4T8y7',
  'vMtqTEhMVnHk0c7N22JNSU531szP22ZeVF3Hs6uw4iwiJkGzpqi7SDMyPU/q0cS8ushWODI6ab21us9N',
  'QT9MXOfYy8jL41JEQE3+ysTI3GVRTlJZd+LRztLrXk5P0Lmts9U2Ky1ExLO2w/FXT0xDQkntwrm+1Ew+',
  'QEx72M/Ozs/uW0dFTvLOx8zfbVhTVllm79PR0ORhU1BaaeTg2dri7mRabMi4tcRUOThCZtrZ2M7Hy/FK',
  'PkNf1MjL1en1Y1ZMTVzizs3U52tfWFVZaOrX0tvpbF1bXWFu5t7Z3u9qZFxiaf3v3uHk9m5lfuXZ5mFP',
  'T2TdztDV2e5eUVZk5+N+bP7e1dnoc25vbnL34tzk7nz/fXZqbPPWzs7kdFhbZXj26t3T1vhQTE5l/u73',
  '5dvlclxYbuTU0czNy9Dcd1xWVmX9393e3upqU0tPX+vn3+Lh7WtZV2jp2NHOzNDbaV1bXmBn797Y331k',
  'XV1WVFl28nFZVmT++2Vm8t7ifHj59GtcWF1z/W9neOvj5enh3uHuenbu6/1oZ3FxbW137ern5uDk6/f4',
  '9uzveWtqe+jq737q6fV+dvXt7/14dWppb3l5bm57fm9ode/l725mb/Pv7+3j3+5uavrr7Pt4ffX4cWhq',
  'dX15en309Pfy8e7u9PTy8ff7eXF69fD2/fXt6uzv8fX+f//8/Xh1d3Z0bnB1fvj9+vXx8O/v7/f//f99',
  'efv7+/j7fnJxfvf7/H18/31/fn19fv79/P38+P17enn//Pb7fHh9+v78/fz2fXh8fXx8fn74+Xr//3l+',
  'fH55+v94fXz6+n19env7/XR1/Pv4df/5+3p5+fz/fnlz+395/f18//p+d3z9/vj7fXr++/x3c3z/e/T6',
  'evv8/v77fvv5e3T873l8evp6c3b49f/8fPX0e3Xw/3x2en95+vF38Xt+/XL4fvT3aO15ff307G91++56',
  '9Pd+c3xseez7b/DyeXFx7fFoeuz2d/lvcfz1+frteXd8a/np/mz1+Wr59Pnw+Hxo9fh/bnLkeGT8//Do',
  'eXV86mLy5X/8bXH6/3vr6XVv+ndufPx27PBj8OJkdWtr6N9uZu/gaGH/+OrpX2fo3GRc8d7hXGXx9Wzv',
  'eXn85XNh8e9793fy9PLxdW74bul3Zfh/3fdoanr363BlcePpdmJm3ONtYm3b6HNnbe3w+ndhcH3s+nZy',
  '8OVtaux9bm1t595wamvu7OhtYfnj6Gtf8dzmW17h2HZZauntZGTs7uvqbvnp7Gdq5u5rburmamz07vf5',
  '7e929PZda+3s6+pfW+3U+GBj7dvpXlTs1/xaZ9/aeGZn6OV1ZHTs+Wp0+P186u5zb+zefF9v7+d/Z2vw',
  '/HXs6Hhq+93rb2r48m1n9fX7b3/6fPp4eu779Pr47/R5b3Xs/m9vbN/ecltr6OJ0XWXr3+leWunU8Vxn',
  '499tXnXr7mtrfujmbnHv6O/+fXVuee/8a2vi63l8/X5t/exuZfvg7Gdn/untd2356vRwbHzs7Ptjcujr',
  'd2/r7G9x6eb1/nx0+er6amv27PN4fu3r+3Bqcu7t8ntravbi+mtu7+H4Y2Xx5HxkbOXfcGb95ul4a3fs',
  '7nF+3tz3anjo6Xdnbvf2bmdt/fd4b3b18Ph9//Hv9n797+7469LLz+Dq397yZGN49mxcXGVpX1xgcPx4',
  'cvzp5u3v6uLl7OLOyMzc7+zsZVVSXm1lXVxrbmheYfvp6O3k29rg7+3q6/92zru2vMvU1edMPj9NYVdP',
  'U252WE1T7NfW187GyNTzfO77ZlvHr6qvw9vraj8zNkf/XUxLYnRPR03YxcPHx7/E1lxVZWleT+SvpKa0',
  '2PJtRTAtO2zZWkxV+2RHR2/CvsHGwcHQWUhNXFtUUM+roKGvydtiPSwrN13oVE5o5lw/Q/y8trq8vb3a',
  'SDw/TUxKUeixop2irsHqQSwmKjlPVVrtyc9jTmjKwsfKwb3LWkRETkpGS33OsqKbnKi+XzspICIuTH7k',
  'ybu6z1xd1cbO3NTI0kg2Nj9NS1jTu6qemp2pw0oxIx4hLk7eybu0t81aWd/S4OnRx9VSQENNTU1X18XG',
  'saCana/fSDYlHSAyes/Ouq6wy0lN4t1cWc++zFBETFNEPUvaxs3QsZ+cpbx8ZzglHyQ4TGjOtKyyyO7w',
  'bUg/TtjI2enq4F5AP0/53OzLwMC9qKOqxU9VPSsiJzxq6c2zq6/HY3pZPzhA4sva2s7F6khIV2tcWM/G',
  'xOnEpqaz4mDXPSclL09UU76uq7zj1OtGNjhl4O3ky7vSWlJfW0lK6s/N4tPO3tisrbXQ3c5BKysySkRP',
  'vrGwv8/G/kM5Pl5gWc7Evt1n71xKRUza+9vUyMr0WMytsMPKwss8LTM9PTxZure+w7/CWD5JU09Ja8bM',
  '4eXZ5E5KXXFsZdrK1fbq9nW8r7bCwsZeNTI5PTtHzby+yMPDe0pMWVhObc3V5PXedlFOaW9t/9bR3vTq',
  '+GVP1K6ywb261jwzPTw0Pt7M19K/xmxk5fJaZNjSef7keFVPXmhcad7a5Ojg32tn+GnVsbS7tLXMVFFK',
  'OjlGS01e6+fw8+fr6+Xb19na3eL9aWlbXl1iamr4fv706+7r6ubGur6+uL7Y3OxPR05NR05bVFhvbWrw',
  '5Ofl2Nzg3N7p7ur8eHhxbGttamtsbW1xbXrNyM3CvsjLx9Tw7fdYVmJUT1peT1deXFRlamRw6uvt3trg',
  '3trf5d3j8+jseXp+bHDM5vTK0O3e2uth7e1f7f12WN94T/b+T9/tXt7V1nrVzOvizt162+N3W/VnVVJf',
  'TlVdTF50XWFk92Zy99xo2ebp2nLk2O/hWdHcU/bYa1xj/l5mWt70Xdz93Wns3GHt52B21W9d3G5Y1VPp',
  'dVvWbVfPSt/+7l7aYuBg7WXy6Htc2WDiXdh651XVaWzsX9ZU1V3RWW988e12ZuraV/F731ns2EzRaXh9',
  'atBJ2t5O6tVZ3nPhX3PdXO3fWdhV01l62Px5XubWXGfLY1Lb61pk2OJMxUnXaX5h1exXWLo2ztZQ6/zb',
  'WG3YVdLyTMdLdNhZ4uhV3l/oVcpnUs5ldXLjeXPye2TQUPnOTdtR0lnjd+vvXdPuUObm6U3KV99i3/Bj',
  'aeFtefNfykPK7l3r+HraTt1k21V9zW5Hwl9c51fT30vU/Wh2bsZDasdL129Zykjf0EnaWM1oSb5O/+1h',
  'z0jcykHT3EnNX9VDw2pO0v9X5dxfXMVBy1zv4Vl8z1DSQ71MXM5T0k3ecvLvVct4VtJOzE/j4l9ey07Q',
  'UdJSyUXKSsNHbc1xTs5f9tlg4E/Obmhf2GZs6OVXWchgaFTJStBiadJWX81U/mxu1FtkyD/IX9pL3M5J',
  '7dBRWMtnX+R1X81RbejpblzPZF3PUMxHx0vMVV3b0EfUaOnaWtpQ2ORfWtBdb+bjVVXFYV9YykrQZ2bU',
  'V33aVtlV1P1iYsxWYm3FPMFPzkrMTujn3krOZuht5GPsbNNDwU5p0mrsXtFuX9pVcc5GzHTsT8dM4lfN',
  'Y3ln2Vtt1FlZ1s5Dzm7oTdF4ZWzcUMpY7nT310C8R+3aWttU5t5u4lXlyj/T2UvW7NtGy2duYNNlfmvT',
  'UHLXak3LdVfYa2zeZm1w3W9WzGZc1lvlef/WR8ljXdhias1Z7VnOSd7WSdHtVdNcbNNa/mPXZ1fMYlzR',
  'VermZddMzWFe1l5rzFbuZ9tO391Y2Wz83W9P09hXWsZdS8z5UX/W70vETujuYuzsXN5k4d1V1l/34mhf',
  '2WXtXNhf6upY01jq7e/7XuHfYGHOb2B21E3t3fhX2/Bf6uJjaOv93Vbc+P7s6Wjw4uduZNZzb/T39V35',
  'cWJ5XN1rYt9o3mzs2mfq1Gve/tln6flo617ed+nh/tr49Ori1+HgzONv2G5j395X+fv2T+NqX+bxbmTe',
  'b1jgb01a11xU3d9d5s/sYdTcU9bpaHp/5ExpbktXW1tMW29dedfa3M3X3t3gc/5pXWBaaL/O1bm80MK9',
  '53zPX0RfVj9MWk1L6Htf1dbd2s7X6NXiaexfa1hdZ1J6XnX4/eDzxbbPurLExr/CTP/iO0VNQj1N+UXr',
  'y+vPycPizchf7HpYTk9cRVdiVXPp3eHTztnX07bEybS908q9V07ZSztQUTxM71Zcys7hxMXR18rsXvRY',
  'TE5XS05rXHPl19zVy9nP2N/FttK+sdPNxslLWs47R2RHRVDWTX3F6NXLyN/eyV5u71RaTmdKWmtS7XTo',
  '4eTT6NvY/uD8ub7asLrdw795Sc5TOV1PQUPrXUjM1XjMyc/iydhm3fpWXGVUUWlbXXHtbeHf6N3g4enj',
  'aci21buxx9G/x0V53zxCXEc9XOpL78fj18nI3N3IZGv/Xk9SZU5YZXRn79nr29nc3PjZafzyVc284b22',
  'xc6/xkps3zxEUkdAVOFS9MPdzcnI1enMXV5gT1NIYVFX+W7c7c/Y287o2/hycFZpUGFcVs+80r2xxcS/',
  'x05Y7Dk/SkA/TOJV3sPPx8fB09/RXVNSTkhIU1RU8N/e0szN1M7a7HBrWU9YUFNZaWjvu77PtLjfyMhW',
  'QlZJNkVSQVHg0uPHvc7IyNN0bWdJSk1LSlVwaeTRz9HMzN3b7WxbVVlNVVldbf7f3tnV173C1r7DePvb',
  'TT9WTD5PaV1gzszeysjT6drqUF1YTk5WaFh/3OPb09Ld3t7/Z2VgVlpfXWZ79Ojk29/e4e/wys53x8tl',
  '9N5fR2RiRlv+aGPa0PLWz9/y5e5bX2NbVWJ3XvPn5Ofb1fPd43hva2pZZGVhb3nu8Ofh6uPw7f1tfdfX',
  'ec/Oc+/da1Rqa1Jcfmpn697159vo7+/sbmd4Zl9pb2tu8O/16OTq7+zwd3N3a2htb25x+vj57ezu8O70',
  'fHx55e173uN6+OxtYXJtX2j/dHHs6PLr5Oz68flxbHRsaG9zdnj08vTt7e729fh1cnZua3J0c3v59ffv',
  '7vTz9fx8eXd69Xj57fr69/V2eP5xcnZ9dXr2/fz38/v89v58fX53d3x6eXz8//74+vv7+f1/f356en16',
  'e31+f//6/fz6/Pz//vz4fvz3fn//fnh6fHl6ff19/Pn7+/v6/v7+fXt7fHp8fn7//vz8/fv8/f7/fn19',
  'fXx8fn5//v79/fz9/v5/f31++v3++Pr//fx9en18eXt+fX39+/38+vz+/f59fH58e31+fX79/f78+/79',
  '/v5+fX58fX19fn7+/v78/f7+/v9+f/v+//v8fv/9fnv/fnt9/359/f3//vz+f/7+fn5+fn1+f37//v7/',
  '/f3+////fn5+fn5+f3///v/+/v7///9/fn/7/v77/f/+/X58f358ff9+fv7+/v78/n/+/359fn59fn9+',
  '//7+/v79//7//35+f35+f3////7+/v7+/v//fn79/X/9/P5//v59fv9+ff//fv/+/v/+/v///n9+f39+',
  'fv9/f//+///+/////39+f39+//9////+//7///9//35//v3//v3+//7+fn7/fn5//37//v///v7///5/',
  'f/9/fn7/f3////////7///5/////fv//fn///////v9///9/f///fn//f//////+//7/////////////',
  '////////f///f3///3///3/////+//////////9//3///3//////f/9///9//3///////////////3//',
  '/////////////////////////////3//////f///////////////f39/f39/f39/f/9///9///9//39/',
  'f/9//////3///////3////9/////////f/9/f3//f3///////////3//f39/f///f3///3//f///////',
  '////////////////////f///////f/9///9///9//39/f/9//3///3//////////////////////////',
  '////////////////f/////////////////////////9//////3//f///////////////////////////',
  '////////f/////9///////////////9/f39//3///3//f///f/9/////////////////f/////////9/',
  'f///f/////////////////////////9///7///7/////f///f/////////9/f//////+/v//////////',
  'f39/f39/f39//39///9/f3////////9///7//v/////////+////f39///9///7//37//39/fv////9/',
  '/v7///7+/35//39/f/7///7/f37//v//////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '////////////////////////////////////////////////////////////////////////////////',
  '//////////////////////////////////////////8='
];

/**
 * Compact 8 kHz mono ITU-T G.711 u-law spoken speech clip (~1.08 s, "nihao ceshi"),
 * decoded and linearly upsampled to 16 kHz mono 16-bit PCM for cloud STT probing.
 */
export class SpeechProbeAudio {
  private static cachedUlaw8k: Uint8Array | null = null;
  private static cachedPcm16kBytes: Uint8Array | null = null;

  private static getProbeUlaw8k(): Uint8Array {
    if (SpeechProbeAudio.cachedUlaw8k !== null) {
      return SpeechProbeAudio.cachedUlaw8k;
    }
    const base64: string = PROBE_ULAW_BASE64_CHUNKS.join('');
    const helper: util.Base64Helper = new util.Base64Helper();
    const decoded: Uint8Array = helper.decodeSync(base64);
    SpeechProbeAudio.cachedUlaw8k = decoded;
    return decoded;
  }

  public static decodeG711UlawSample(uByte: number): number {
    const u: number = (~uByte) & 0xFF;
    const sign: number = u & 0x80;
    const exponent: number = (u >>> 4) & 0x07;
    const mantissa: number = u & 0x0F;
    let sample: number = (((mantissa << 3) + 0x84) << exponent) - 0x84;
    if (sign !== 0) {
      sample = -sample;
    }
    return sample;
  }

  public static decodeSpeechProbePcm16k(): Int16Array {
    const src: Uint8Array = SpeechProbeAudio.getProbeUlaw8k();
    const n8: number = src.length;
    const out: Int16Array = new Int16Array(n8 * 2);
    for (let i: number = 0; i < n8; i++) {
      const s0: number = SpeechProbeAudio.decodeG711UlawSample(src[i] & 0xFF);
      const s1: number = i + 1 < n8
        ? SpeechProbeAudio.decodeG711UlawSample(src[i + 1] & 0xFF)
        : s0;
      out[i * 2] = s0;
      out[i * 2 + 1] = Math.trunc((s0 + s1) / 2);
    }
    return out;
  }

  public static buildProbePcm16kBytes(): Uint8Array {
    if (SpeechProbeAudio.cachedPcm16kBytes !== null) {
      return new Uint8Array(SpeechProbeAudio.cachedPcm16kBytes);
    }
    const pcm16: Int16Array = SpeechProbeAudio.decodeSpeechProbePcm16k();
    const bytes: Uint8Array = new Uint8Array(pcm16.length * 2);
    for (let i: number = 0; i < pcm16.length; i++) {
      const v: number = pcm16[i] & 0xFFFF;
      bytes[i * 2] = v & 0xFF;
      bytes[i * 2 + 1] = (v >>> 8) & 0xFF;
    }
    SpeechProbeAudio.cachedPcm16kBytes = bytes;
    return new Uint8Array(bytes);
  }

  public static encodePcm16ToWavBytes(
    samples: Int16Array,
    sampleRateHz: number = 16000
  ): Uint8Array {
    const pcmByteLength: number = samples.length * 2;
    const out: Uint8Array = new Uint8Array(44 + pcmByteLength);
    SpeechProbeAudio.writeWavHeader(out, sampleRateHz, pcmByteLength);
    for (let i: number = 0; i < samples.length; i++) {
      const v: number = samples[i] & 0xFFFF;
      const offset: number = 44 + i * 2;
      out[offset] = v & 0xFF;
      out[offset + 1] = (v >>> 8) & 0xFF;
    }
    return out;
  }

  public static encodePcm16BytesToWavBytes(
    pcmBytes: Uint8Array,
    sampleRateHz: number = 16000
  ): Uint8Array {
    const pcmByteLength: number = pcmBytes.length;
    const out: Uint8Array = new Uint8Array(44 + pcmByteLength);
    SpeechProbeAudio.writeWavHeader(out, sampleRateHz, pcmByteLength);
    out.set(pcmBytes, 44);
    return out;
  }

  public static buildProbeWavBytes(): Uint8Array {
    const pcmBytes: Uint8Array = SpeechProbeAudio.buildProbePcm16kBytes();
    return SpeechProbeAudio.encodePcm16BytesToWavBytes(pcmBytes, 16000);
  }

  private static writeWavHeader(
    buf: Uint8Array,
    sampleRateHz: number,
    pcmByteLength: number
  ): void {
    const safeRate: number = Math.max(8000, Math.floor(sampleRateHz));
    const channels: number = 1;
    const bitsPerSample: number = 16;
    const blockAlign: number = channels * (bitsPerSample / 8);
    const byteRate: number = safeRate * blockAlign;
    const riffChunkSize: number = 36 + pcmByteLength;

    // RIFF
    buf[0] = 0x52; buf[1] = 0x49; buf[2] = 0x46; buf[3] = 0x46;
    SpeechProbeAudio.writeUint32LE(buf, 4, riffChunkSize);
    // WAVE
    buf[8] = 0x57; buf[9] = 0x41; buf[10] = 0x56; buf[11] = 0x45;
    // fmt 
    buf[12] = 0x66; buf[13] = 0x6D; buf[14] = 0x74; buf[15] = 0x20;
    SpeechProbeAudio.writeUint32LE(buf, 16, 16);
    SpeechProbeAudio.writeUint16LE(buf, 20, 1);
    SpeechProbeAudio.writeUint16LE(buf, 22, channels);
    SpeechProbeAudio.writeUint32LE(buf, 24, safeRate);
    SpeechProbeAudio.writeUint32LE(buf, 28, byteRate);
    SpeechProbeAudio.writeUint16LE(buf, 32, blockAlign);
    SpeechProbeAudio.writeUint16LE(buf, 34, bitsPerSample);
    // data
    buf[36] = 0x64; buf[37] = 0x61; buf[38] = 0x74; buf[39] = 0x61;
    SpeechProbeAudio.writeUint32LE(buf, 40, pcmByteLength);
  }

  private static writeUint32LE(buf: Uint8Array, offset: number, value: number): void {
    buf[offset] = value & 0xFF;
    buf[offset + 1] = (value >>> 8) & 0xFF;
    buf[offset + 2] = (value >>> 16) & 0xFF;
    buf[offset + 3] = (value >>> 24) & 0xFF;
  }

  private static writeUint16LE(buf: Uint8Array, offset: number, value: number): void {
    buf[offset] = value & 0xFF;
    buf[offset + 1] = (value >>> 8) & 0xFF;
  }
}
